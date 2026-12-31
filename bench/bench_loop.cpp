// -- Benchmarks / The strings of the full soundboard: 32 samples in one visit, both directions at once ------
// OBJECT:    what the piano's strings cost on one thread when they go 32 samples at a time with both of
//            their directions in one pass: the bare passes, and then whole blocks of the closed loop's
//            strings, with all that a string has to do between two visits of the board.
// INVARIANT: every partial of every string is in motion (but where the entry says that they sleep); the
//            counters are taken over partials, directions and samples, so the entries can be compared
//            with those of bench_blocks.cpp, which takes one direction after the other and blocks of 8 or
//            16.
// ENFORCED:  structural (one maker builds all entries' strings); the times are held by nothing:
//            compare.py sets them against baseline.json, and only reports unless BDSM_BENCH_STRICT=1.
// SEE:       resonators/pair_string.hpp (the passes); resonators/pair_body.hpp (what they are made from);
//            junctions/loop_strings.hpp (the strings' lists in a block); junctions/loop_contract.hpp (why
//            32 samples); bench_blocks.cpp (BM_BlockStrings and BM_BlockOwn, the same strings one
//            direction after the other).
//
//   BM_PairStrings/0/s    tail and next head of the strings by their free partials
//   BM_PairStrings/1/s    the same by the own partials of the strings that have a damper, with it on them
//   BM_PairStrings/2/s    free strings whose row has kept its speed: go and next head
//
//   s = 1    one string, C2, whose numbers stay in the processor's nearest memory
//   s = 0    every string of the piano, some 10,000 partials in two directions each
//
//   BM_LoopStrings/h      a block of all strings: the lists of pulls and finish, and of deviation where
//                         strings are asked. h says how they go:
//                           0  all dampers up, by their free partials
//                           1  all dampers at rest, by their own partials (the treble has none: free)
//                           2  all dampers half down, by small steps, nobody asked: once in finish under
//                              the block's moves, and once more for the next block's pulls
//                           3  the same, everybody asked once: three times through the block
//                           4  asleep
//                           5  as 0, and the strings hold the bridge along themselves as well: what comes on
//                              top of 0 are those 114, whose partials the counters leave out
//
//   BM_LoopKeys/note      a blow on one key from rest at 3 m/s, all blocks from the one in which the
//                         hammer is thrown to the one in which it has gone: the same three lists, for this
//                         key's strings alone
//
//   BM_LoudKeys/note/m    a blow on one key from rest at 6 m/s and what follows, 200 blocks in all; its
//                         strings are rods along themselves, and m = 1: they are stretched. What m = 1 costs
//                         more than m = 0 is what the stretch costs, in the blocks under the hammer
//                         (us_struck) and in those after it (us_calm)
//
//   BM_Glide/s            what the stretch costs strings without a pass, on top of m = 0: every partial gets
//                         ahead by what the mean of its string's stretch does, and in one block of eight
//                         that mean is worked out anew. s as in BM_PairStrings
//
// One iteration is a block of 32 samples, or a blow. items_per_second counts partials moved by a sample in
// one direction, ns_per_partial is the time that takes, and core_share_48k the share of a core that the
// entry needs in real time at 48 kHz. For a blow: how many blocks it lasts, and us_a_block, what each costs.
//
// Not here: the soundboard (bench_block_board.cpp), and all of it together (bench_full_piano.cpp).

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/loop_sources.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/junctions/loud_key.hpp"
#include "bdsm/junctions/loud_string.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/own_partials.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/resonators/pair_string.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kB = bdsm::kLoopBlock;  ///< samples in a block
constexpr int kD = bdsm::kPairDirections;
constexpr int kOneString = 36;  ///< C2, alone

/// A string of the engine, which gives the entries' strings their numbers.
struct EngineString {
  /// Unison string `unison` of a key as the key builds it, with its damper's points if it has one.
  EngineString(const bdsm::StringKeySpec& key, int unison, bool felts) : steps(std::max(key.substeps, 1)) {
    using bdsm::Status;
    const bdsm::StringPhysics p = bdsm::StringKey<double>::polarized(key, unison, 0);
    const int modes = bdsm::string_bank_modes(p, kFs);
    const int ports = felts ? 3 : 1;
    arena = std::make_unique<bdsm::HeapArena>(bdsm::CBString<double>::required_bytes(modes, ports));
    const double x = key.damper.position;
    const double at[3] = {key.hammer.strike_position, x, x};
    if (string.init(*arena, modes, ports, steps * kFs) != Status::ok ||
        bdsm::configure_cb_string(string, p, std::span<const double>(at, static_cast<std::size_t>(ports)),
                                  kFs) != Status::ok)
      return;
    if (felts) {
      full = bdsm::damper_c_for_t60(p, x, key.damper.width_m, key.damper.t60_s);
      if (bdsm::configure_damper(string, p, 1, key.damper, full, true) != Status::ok) return;
    }
    ok = true;
  }
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::CBString<double> string;
  int steps = 1;      ///< small steps in a sample
  double full = 0.0;  ///< its damper's strength at rest [kg/s]
  bool ok = false;    ///< it was built
};

/// A string's motion with every partial moving, as pair_state.hpp lays it out.
std::vector<double> all_moving(int modes) {
  std::vector<double> state(static_cast<std::size_t>(bdsm::pair_state_size(modes)));
  for (int n = 0; n < modes; ++n)
    for (int d = 0; d < kD; ++d) {
      state[static_cast<std::size_t>(bdsm::pair_place(n) + d)] = 1e-6 * std::cos(n + d);
      state[static_cast<std::size_t>(bdsm::pair_speed(n) + d)] = 1e-3 * std::sin(n + d);
    }
  return state;
}

/// The counters of an entry whose iterations are blocks of 32 samples in which `partials` partials moved
/// in both directions.
void count(benchmark::State& state, int partials) {
  const double samples = static_cast<double>(state.iterations()) * kB;
  const double moved = samples * partials * kD;
  state.SetItemsProcessed(static_cast<std::int64_t>(moved));
  state.counters["partials"] = partials;
  state.counters["ns_per_partial"] =
      benchmark::Counter(moved * 1e-9, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  state.counters["core_share_48k"] =
      benchmark::Counter(samples / kFs, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

// ===========================================================================================================
// The passes
// ===========================================================================================================

/// The strings of the default piano, or C2's first alone, each once for its two directions.
struct PairRig {
  /// One string: the engine's, and what is made of it.
  struct One {
    One(const bdsm::StringKeySpec& key, int unison, bool felts) : from(key, unison, felts) {}
    EngineString from;
    std::unique_ptr<bdsm::HeapArena> arena;
    bdsm::PairBody body;
    bdsm::PairString<kB> free;
    bdsm::OwnPartials shape;
    bdsm::PairString<kB> own;
    std::vector<double> state;
  };
  PairRig(bool one, bool felts) {
    const auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
      if (one && k != kOneString - bdsm::PianoSpec::kLowestNote) continue;
      const bdsm::StringKeySpec& key = spec->keys[k].key;
      if (felts && !key.damper.has_damper) continue;
      for (int i = 0; ok && i < (one ? 1 : key.unison); ++i) ok = add(key, i, felts);
    }
  }
  /// Builds unison string `unison` of a key and its tables, every partial in motion.
  bool add(const bdsm::StringKeySpec& key, int unison, bool felts) {
    using bdsm::Status;
    strings.push_back(std::make_unique<One>(key, unison, felts));
    One& s = *strings.back();
    if (!s.from.ok) return false;
    const int modes = s.from.string.bank().modes();
    s.arena = std::make_unique<bdsm::HeapArena>(bdsm::PairBody::required_bytes(modes) +
                                                2 * bdsm::PairString<kB>::required_bytes(modes) +
                                                bdsm::OwnPartials::required_bytes(modes));
    if (s.body.init(*s.arena, modes) != Status::ok ||
        s.body.build(s.from.string, s.from.string, s.from.steps, 1.0 / kFs) != Status::ok ||
        s.free.init(*s.arena, modes) != Status::ok || s.free.build(s.body.source()) != Status::ok)
      return false;
    if (felts) {
      std::vector<bdsm::la::Dd> scratch(bdsm::OwnPartials::scratch(modes));
      if (s.shape.init(*s.arena, modes) != Status::ok ||
          s.shape.build(s.body.felt(), s.from.full, scratch) != Status::ok ||
          s.own.init(*s.arena, modes) != Status::ok || s.own.build(s.shape, 1.0) != Status::ok)
        return false;
    }
    s.state = all_moving(modes);
    partials += modes;
    return true;
  }
  std::vector<std::unique_ptr<One>> strings;
  int partials = 0;
  bool ok = true;  ///< everything was built
};

/// A block of every string: its state over the moves of its row, then what it will push in the next one.
void BM_PairStrings(benchmark::State& state) {
  const int kind = static_cast<int>(state.range(0));
  bdsm::DenormalGuard guard;
  PairRig rig(state.range(1) == 1, kind == 1);
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  // Moves small enough that nothing grows over the iterations: the partials ring on by themselves.
  std::array<double, static_cast<std::size_t>(kD * kB)> d{};
  for (std::size_t m = 0; m < d.size(); ++m) d[m] = 1e-6 * std::sin(0.7 * static_cast<double>(m));
  std::vector<double> pushes(rig.strings.size() * d.size());
  for (auto _ : state) {
    std::fill(pushes.begin(), pushes.end(), 0.0);
    for (std::size_t i = 0; i < rig.strings.size(); ++i) {
      PairRig::One& s = *rig.strings[i];
      double* const x = s.state.data();
      double* const p = &pushes[i * d.size()];
      if (kind == 1) {
        s.own.tail(d.data(), x, x);
        s.own.head(x, {1e-4, 1e-4}, p);
      } else {
        if (kind == 2)
          s.free.go(x, x);
        else
          s.free.tail(d.data(), x, x);
        s.free.head(x, {}, p);
      }
    }
    benchmark::DoNotOptimize(pushes.data());
    benchmark::ClobberMemory();
  }
  count(state, rig.partials);
}
BENCHMARK(BM_PairStrings)->ArgsProduct({{0, 1, 2}, {1, 0}})->Unit(benchmark::kMicrosecond);

// ===========================================================================================================
// The closed loop's strings
// ===========================================================================================================

/// The default piano's keys as the closed loop takes them; `along`: with the strings along themselves;
/// `metal`: with their stretch.
struct Keys {
  explicit Keys(bool along = false, bool metal = false)
      : spec(std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs))) {
    bdsm::HeapArena rows(bdsm::PianoStringTable::required_bytes(*spec));
    bdsm::PianoStringTable table;
    if (bdsm::make_piano_strings(*spec, rows, table) != bdsm::Status::ok) return;
    arena = std::make_unique<bdsm::HeapArena>(bdsm::LoopSources::required_bytes(*spec, table, along));
    ok = sources.init(*arena, *spec, table, along, metal) == bdsm::Status::ok;
  }
  std::unique_ptr<bdsm::PianoSpec> spec;
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::LoopSources sources;
  bool ok = false;  ///< everything was built
};

/// Strings in the closed loop, over a bridge that makes the same moves in every block.
struct LoopRig {
  /// All strings of these keys, on a board that knows so many directions.
  explicit LoopRig(std::span<const bdsm::LoopKeySource> keys, int axes = 2) {
    std::vector<bdsm::la::Dd> scratch(bdsm::LoopStrings::scratch(keys));
    arena = std::make_unique<bdsm::HeapArena>(bdsm::LoopStrings::required_bytes(keys, axes));
    ok = strings.init(*arena, keys, axes) == bdsm::Status::ok &&
         strings.build(keys, 1.0 / kFs, scratch) == bdsm::Status::ok;
    if (!ok) return;
    for (int i = 0; i < strings.strings(); ++i) partials += strings.string(i).partials();
    // Moves without a mean, so that the ends stay where they are.
    d.resize(strings.rows().numbers());
    none.resize(static_cast<std::size_t>(strings.rows().count()), 0.0);
    for (std::size_t i = 0; i < d.size(); ++i)
      d[i] = 1e-6 * (i % 2 == 0 ? 1.0 : -1.0) * std::sin(0.7 * static_cast<double>(i / 2));
  }
  /// Every string from the same motion, every damper at `share` of its strength.
  void start(double share) {
    strings.clear();
    for (int s = 0; s < strings.strings(); ++s)
      strings.set_state(s, all_moving(strings.string(s).partials()).data(), {}, {});
    for (int k = 0; k < strings.keys(); ++k) strings.set_damper(k, share);
  }
  /// A block of all strings on this thread. The bridge would make its moves without the strings, too, and
  /// their pulls are not worked out: a loud string's ledger sees work that nobody has done.
  void block() {
    strings.use_loop(strings.choose_loop());
    strings.give_free_moves(d.data(), none.data(), none.data());
    list(bdsm::LoopPhase::pulls);
    strings.give_moves(d.data());
    strings.give_forces(d.data());
    list(bdsm::LoopPhase::deviation);
    list(bdsm::LoopPhase::finish);
  }
  void list(bdsm::LoopPhase phase) {
    const int units = strings.begin(phase);
    for (int u = 0; u < units; ++u) strings.run_unit(phase, u);
  }
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::LoopStrings strings;
  std::vector<double> d;     ///< [row][32]
  std::vector<double> none;  ///< [row]: the bridge's references, all 0
  int partials = 0;
  bool ok = false;  ///< everything was built
};

/// A block of every string, as it goes when the board has closed the loop.
void BM_LoopStrings(benchmark::State& state) {
  const int how = static_cast<int>(state.range(0));
  bdsm::DenormalGuard guard;
  const auto across = []() -> LoopRig& {
    static const Keys keys;
    static LoopRig made(keys.sources.keys());  // building it takes a second or two
    return made;
  };
  const auto along = []() -> LoopRig& {
    static const Keys keys(true);
    static LoopRig made(keys.sources.keys(), 3);
    return made;
  };
  LoopRig& rig = how == 5 ? along() : across();
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  rig.strings.ask(how == 3 ? bdsm::LoopStrings::Asks::all : bdsm::LoopStrings::Asks::struck);
  rig.start(how == 0 || how == 5 ? 0.0 : how == 1 ? 1.0 : 0.5);
  if (how == 4) rig.strings.clear(), std::fill(rig.d.begin(), rig.d.end(), 0.0);
  for (int i = 0; i < 20; ++i) rig.block();  // until all go by the partials that suit them
  for (auto _ : state) {
    rig.block();
    benchmark::ClobberMemory();
  }
  const bdsm::LoopStrings::Census c = rig.strings.census();
  state.counters["asleep"] = c.asleep;
  state.counters["free"] = c.free;
  state.counters["pressed"] = c.pressed;
  state.counters["own"] = c.own;
  count(state, rig.partials);
}
BENCHMARK(BM_LoopStrings)->DenseRange(0, 5)->Unit(benchmark::kMicrosecond);

/// A blow. The bridge stands still: what it does changes nothing of the work.
void BM_LoopKeys(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const Keys keys;
  const auto k = static_cast<std::size_t>(state.range(0) - bdsm::PianoSpec::kLowestNote);
  if (!keys.ok || k >= keys.sources.keys().size()) {
    state.SkipWithError("no such key");
    return;
  }
  LoopRig rig(keys.sources.keys().subspan(k, 1));
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  std::fill(rig.d.begin(), rig.d.end(), 0.0);
  std::int64_t blocks = 0;
  for (auto _ : state) {
    rig.strings.clear();
    if (!rig.strings.strike(0, 0, 3.0)) {
      state.SkipWithError("the hammer was not thrown");
      break;
    }
    do {
      rig.block(), ++blocks;
    } while (rig.strings.struck(0));
    benchmark::ClobberMemory();
  }
  state.counters["partials"] = rig.partials;
  state.counters["blocks"] =
      benchmark::Counter(static_cast<double>(blocks), benchmark::Counter::kAvgIterations);
  state.counters["us_a_block"] = benchmark::Counter(
      static_cast<double>(blocks) * 1e-6, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}
BENCHMARK(BM_LoopKeys)->Arg(24)->Arg(36)->Arg(60)->Arg(84)->Arg(108)->Unit(benchmark::kMicrosecond);

/// A hard blow and 200 blocks, with a stretch or without. The bridge stands still and answers a key as a
/// soundboard would, a little and at once: the work is that of a real one.
void BM_LoudKeys(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const Keys keys(true, state.range(1) == 1);
  const auto k = static_cast<std::size_t>(state.range(0) - bdsm::PianoSpec::kLowestNote);
  if (!keys.ok || k >= keys.sources.keys().size()) {
    state.SkipWithError("no such key");
    return;
  }
  LoopRig rig(keys.sources.keys().subspan(k, 1), 3);
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  std::fill(rig.d.begin(), rig.d.end(), 0.0);
  std::array<int, bdsm::kLoopKeyRows> row{};
  const int n = rig.strings.rows_of(0, row.data());
  std::vector<double> answers(static_cast<std::size_t>(n * n * kB));
  for (int i = 0; i < n; ++i) answers[static_cast<std::size_t>((i * n + i) * kB)] = -1e-5;
  for (const bdsm::LoopDampers which : {bdsm::LoopDampers::up, bdsm::LoopDampers::down})
    rig.strings.set_local(0, which, answers.data());
  rig.strings.set_damper(0, 0.0);
  constexpr int kBlocks = 200;
  using Clock = std::chrono::steady_clock;
  double struck_us = 0.0, calm_us = 0.0;
  std::int64_t struck = 0, calm = 0, loud = 0;
  for (auto _ : state) {
    rig.strings.clear();
    if (!rig.strings.strike(0, 0, 6.0)) {
      state.SkipWithError("the hammer was not thrown");
      break;
    }
    Clock::time_point from = Clock::now();
    int block = 0;
    do {
      rig.block(), ++block;
    } while (rig.strings.struck(0) && block < kBlocks);
    const Clock::time_point gone = Clock::now();
    struck_us += std::chrono::duration<double, std::micro>(gone - from).count(), struck += block;
    for (; block < kBlocks; ++block) rig.block(), ++calm;
    calm_us += std::chrono::duration<double, std::micro>(Clock::now() - gone).count();
    loud += rig.strings.census().loud;
    benchmark::ClobberMemory();
  }
  state.counters["partials"] = rig.partials;
  state.counters["loud"] = benchmark::Counter(static_cast<double>(loud), benchmark::Counter::kAvgIterations);
  state.counters["us_struck"] = struck > 0 ? struck_us / static_cast<double>(struck) : 0.0;
  state.counters["us_calm"] = calm > 0 ? calm_us / static_cast<double>(calm) : 0.0;
}
BENCHMARK(BM_LoudKeys)->ArgsProduct({{21, 28, 36, 60, 84}, {0, 1}})->Unit(benchmark::kMicrosecond);

/// Strings without a pass, their bridge at rest.
void BM_Glide(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const Keys keys(true, true);
  if (!keys.ok) {
    state.SkipWithError("the piano was not built");
    return;
  }
  constexpr int kC2 = 36 - bdsm::PianoSpec::kLowestNote;
  const std::span<const bdsm::LoopKeySource> all = keys.sources.keys();
  const LoopRig rig(state.range(0) == 0 ? all : all.subspan(kC2, 1), 3);
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  struct Quiet {
    const bdsm::LoudString* string;
    std::vector<double> state;
    double pull = 0.0;  ///< the mean of its stretch [N]
  };
  std::vector<Quiet> quiet;
  for (int k = 0, s = 0; k < rig.strings.keys(); ++k)
    for (int i = 0; i < rig.strings.stretch(k).strings() && (state.range(0) == 0 || i == 0); ++i, ++s)
      quiet.push_back({&rig.strings.stretch(k).string(i), all_moving(rig.strings.string(s).partials())});
  int partials = 0;
  for (const Quiet& x : quiet) partials += x.string->partials();
  constexpr std::array<double, 2> kStill{};
  unsigned block = 0;
  for (auto _ : state) {
    for (Quiet& x : quiet) {
      if (block % 8 == 0) x.pull = x.string->mean(x.state.data(), kStill);
      x.string->glide(x.state.data(), kStill, x.pull);
    }
    ++block;
    benchmark::ClobberMemory();
  }
  count(state, partials);
}
BENCHMARK(BM_Glide)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);

}  // namespace
