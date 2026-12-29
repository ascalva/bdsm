// -- Tests / struck keys in the closed loop: hammers on a small piano and an exact board --------------------
// OBJECT:    the tests of junctions/loop_key.hpp, and of what junctions/loop_strings.hpp does with
//            hammers: five keys, four of them with a hammer, played in blocks as the loop's contract has
//            it, on the tests' own board (dense_board.hpp).
// INVARIANT: the reference is the same strings, hammers and board solved together in every sample. It
//            knows nothing of blocks of 32, of loops, answers or lists (loop_rig.hpp, Stepped). What a
//            key does with moves that come after it was asked has a reference of its own (AfterAsking
//            below), which adds up two motions as the overview of loop_key.hpp says, each of them taken
//            by other passes than the key's.
// ENFORCED:  by construction.
// SEE:       junctions/loop_key.hpp (its overview: what a key pulls, how it feels itself, what comes
//            after the last closing); loop_rig.hpp (the small piano, the reference, a block's order);
//            test_loop_strings.cpp (the same without hammers); test_block_key.cpp (a struck key by
//            itself).
//
// What could go wrong, and which case would show it.
//
//   a blow at the wrong sample or with the wrong         "hammers in the loop are those solved sample by
//   felt, a damper that lifts late or falls through      sample"
//   the hammer, strings that lose something on their
//   way over or back, a catch missed or told twice
//   answers of the board at the wrong row, lag or         "a key feels itself"
//   loop, or counted twice
//   a force that the board feels and the string does     "it pulls what the board was told"
//   not; felts that lose their distance to the
//   strings
//   a unit that reads what another one writes            "whoever runs the units"
//   something left over after clear()                    "clear"
//   a hammer made of nonsense; an allocation while       "refusals, memory, and nothing allocates"
//   playing

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <random>
#include <utility>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/loop_key.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_rig.hpp"
#include "dense_board.hpp"
#include "loop_rig.hpp"
#include "rt_probe.hpp"

namespace {

using namespace looprig;

// ===========================================================================================================
// The small piano, and what is played on it
// ===========================================================================================================

/// Five keys: two and three strings, one key without a hammer, one whose string goes in five small steps
/// a sample, and one without a damper. `along`: some of them hold the board along themselves as well.
const Keys& small_piano(bool along = false) {
  using enum Keys::Along;
  static const Keys two({{{33, 34}, 2, 0, true},
                         {{57, 58, 59}, 2, 0, true},
                         {{76, 77, 78}},
                         {{84}, 2, 5, true},
                         {{93, 94}, 0, 0, true}});
  static const Keys three({{{33, 34}, 2, 0, true, each},
                           {{57, 58, 59}, 2, 0, true, one},
                           {{76, 77, 78}, 2, 0, false, one},
                           {{84}, 2, 5, true, one},
                           {{93, 94}, 0, 0, true}});
  return along ? three : two;
}

/// A hammer thrown.
struct Blow {
  int block, key, sample;
  double speed;
  bool una_corda = false;
};
/// Alone and together, on strings that have only just been set in motion, at the first sample of a block
/// and at its last, twice in a block, twice while the hammer is still near, soft and loud, and with the
/// una corda pedal.
const std::vector<Blow> kBlows{
    {0, 3, 14, 2.0},  {2, 0, 0, 3.0},        {2, 1, 17, 1.0},  {3, 3, 31, 4.0},  {4, 4, 5, 2.0},
    {4, 4, 20, 2.5},  {20, 1, 8, 5.0, true}, {24, 1, 3, 2.0},  {27, 1, 30, 4.0}, {40, 0, 12, 0.6},
    {41, 3, 1, 3.0},  {42, 4, 0, 5.0},       {42, 0, 31, 6.0}, {62, 1, 9, 3.0},  {62, 3, 9, 3.0, true},
    {63, 0, 22, 2.0}, {74, 0, 4, 1.0},       {74, 1, 5, 5.0},  {74, 3, 6, 2.0},  {74, 4, 7, 2.0},
    {76, 1, 0, 3.0},  {90, 1, 16, 3.0, true}};
constexpr int kBlocks = 110;

/// The share of its full strength with which each damper presses at a block's start. A key that is struck
/// is held for a while, or let go at once, so that the damper falls while the hammer is still there.
double share_of(int key, int block) {
  if (key == 4) return 0.0;
  if (block >= 56 && block < 70) return 0.35 + 0.05 * key;  // a pedal half up: no damper rests
  if (block >= 70 && block < 80) return 0.0;                // all up
  if (key == 0) return (block > 2 && block < 30) || (block > 40 && block < 50) ? 0.0 : 1.0;
  if (key == 1) {
    if (block == 3 || (block > 20 && block < 26)) return 0.0;
    return block >= 4 && block < 7 ? 0.3 : 1.0;  // let go slowly, on strings with the hammer still near
  }
  if (key == 3) return (block > 3 && block < 12) || block == 42 ? 0.0 : 1.0;
  return 1.0;
}
/// Tells the strings what holds in the block after `block`.
void tell(LoopStrings& strings, int block) {
  for (int k = 0; k < strings.keys(); ++k) strings.set_damper(k, share_of(k, block + 1));
}
/// The hammers of a block.
void strike(LoopStrings& strings, int block) {
  for (const Blow& blow : kBlows)
    if (blow.block == block) REQUIRE(strings.strike(blow.key, blow.sample, blow.speed, blow.una_corda));
}
/// f(key, one) for every hammer that was caught in the block.
template <class F>
void each_catch(const LoopStrings& strings, F&& f) {
  for (const int k : strings.struck_keys())
    for (const LoopKey::Catch& one : strings.hammer(k).catches()) f(k, one);
}
/// The same as strike() for the reference, before sample m of the block.
void strike(Stepped& stepped, int block, int m) {
  for (int k = 0; m == 0 && k < static_cast<int>(stepped.share.size()); ++k)
    stepped.share[at(k)] = share_of(k, block);
  for (const Blow& blow : kBlows)
    if (blow.block == block && blow.sample == m) stepped.strike(blow.key, blow.speed, blow.una_corda);
}

}  // namespace

// ===========================================================================================================
// Against the reference
// ===========================================================================================================

// Claim: with everybody asked until nobody has anything new to say, strings, hammers, felts and dampers
// on an exact board are those that are solved with it in every sample: the rows' moves and forces, the
// catches with their samples and energies, which hammers are near, what the throws have brought, and at
// the end every motion and the energy. Method: 110 blocks with 21 blows, under all kinds of dampers; once
// with the strings across alone, and once with strings that hold the board along themselves too, which
// nobody strikes and which give the struck keys another board.
TEST_CASE("struck keys: hammers in the loop are those solved sample by sample", "[loop][key]") {
  const bool along = GENERATE(false, true);
  const Keys& keys = small_piano(along);
  const std::vector<Motion> start = struck(keys, 41);
  Loop loop(keys);
  Stepped stepped(keys, start);
  loop.start(start);
  double most_d = 0.0, most_e = 0.0, off_d = 0.0, off_e = 0.0, brought = 0.0;
  int most_asks = 0, down = 0, near_otherwise = 0;
  std::vector<Stepped::Caught> caught;
  for (int k = 0; k < kBlocks; ++k) {
    strike(loop.strings, k);
    loop.play();
    most_asks = std::max(most_asks, loop.asks);
    brought += loop.strings.brought();
    down += loop.strings.choose_loop() == LoopDampers::down;
    each_catch(loop.strings, [&](int key, const LoopKey::Catch& one) {
      caught.push_back({key, k * kB + one.sample, one.energy});
    });
    for (int m = 0; m < kB; ++m) {
      strike(stepped, k, m);
      stepped.sample();
      for (int r = 0; r < stepped.n; ++r) {
        most_d = std::max(most_d, std::fabs(stepped.d[at(r)]));
        most_e = std::max(most_e, std::fabs(stepped.e[at(r)]));
        off_d = std::max(off_d, std::fabs(loop.board.moves()[at(r, m)] - stepped.d[at(r)]));
        off_e = std::max(off_e, std::fabs(loop.board.forces()[at(r, m)] - stepped.e[at(r)]));
      }
    }
    if (k % 3 != 0) tell(loop.strings, k);
    loop.finish();
    if (k % 3 == 0) tell(loop.strings, k);
    bool near = false;
    for (int i = 0; i < loop.strings.keys(); ++i) {
      near |= loop.strings.struck(i);
      near_otherwise +=
          loop.strings.struck(i) != (stepped.struck[at(i)] && stepped.struck[at(i)]->key.thrown());
    }
    // With a hammer near nobody sends the piano to sleep.
    CHECK(std::isinf(loop.strings.energy_at_most(1.0)) == near);
  }
  CHECK(near_otherwise == 0);
  CHECK(off_d < 1e-10 * most_d);
  CHECK(off_e < 1e-10 * most_e);
  CHECK(std::fabs(brought - stepped.brought) < 1e-10 * brought);
  CHECK(std::fabs(loop.energy() - stepped.energy()) < 1e-10 * stepped.energy());
  const double off_state = motions_apart(loop.strings, stepped);
  CHECK(off_state < 1e-9);
  CHECK((down > 60 && down < kBlocks - 20));
  // The catches. The list goes key by key within a block, the reference's sample by sample.
  const auto earlier = [](const Stepped::Caught& a, const Stepped::Caught& b) {
    return a.sample != b.sample ? a.sample < b.sample : a.key < b.key;
  };
  std::sort(caught.begin(), caught.end(), earlier);
  REQUIRE(caught.size() == stepped.caught.size());
  CHECK(caught.size() >= 12);
  for (std::size_t i = 0; i < caught.size(); ++i) {
    CHECK((caught[i].key == stepped.caught[i].key && caught[i].sample == stepped.caught[i].sample));
    CHECK(std::fabs(caught[i].energy - stepped.caught[i].energy) < 1e-9 * stepped.caught[i].energy);
  }
  std::printf(
      "[loop] hammers in the loop%s: moves off by %.1e, forces by %.1e, motions by %.1e; %d catches; asked "
      "%d times at the most\n",
      along ? ", strings along as well" : "", off_d / most_d, off_e / most_e, off_state,
      static_cast<int>(caught.size()), most_asks);
}

// Claim: with the board's answers a key that is struck alone is right after one asking, with either loop.
// Without them it takes three or more, and comes to the same. Method: one hammer, all other strings
// regular; the moves of 12 blocks beside the reference. The strings along themselves belong to the board
// that the key feels.
TEST_CASE("struck keys: a key feels itself", "[loop][key]") {
  const Keys& keys = small_piano(GENERATE(false, true));
  const std::vector<Motion> start = struck(keys, 42);
  for (const bool up : {false, true})
    for (const bool local : {true, false}) {
      Loop loop(keys, local);
      Stepped stepped(keys, start);
      for (int k = 0; k < keys.strings(); ++k)
        if (up && k < loop.strings.keys()) loop.strings.set_damper(k, 0.0), stepped.share[at(k)] = 0.0;
      loop.start(start);
      double most = 0.0, off = 0.0;
      int asks = 0;
      for (int k = 0; k < 12; ++k) {
        if (k == 1) REQUIRE(loop.strings.strike(1, 11, 3.0));
        loop.play(local ? 1 : 40);
        asks = std::max(asks, loop.asks);
        CHECK(loop.strings.choose_loop() == (up ? LoopDampers::up : LoopDampers::down));
        for (int m = 0; m < kB; ++m) {
          if (k == 1 && m == 11) stepped.strike(1, 3.0, false);
          stepped.sample();
          for (int r = 0; r < stepped.n; ++r) {
            most = std::max(most, std::fabs(stepped.d[at(r)]));
            off = std::max(off, std::fabs(loop.board.moves()[at(r, m)] - stepped.d[at(r)]));
          }
        }
        loop.finish();
      }
      INFO((up ? "up" : "down") << (local ? ", with" : ", without")
                                << " the board's answers: " << off / most);
      CHECK(off < 1e-11 * most);
      CHECK((local || asks >= 3));
      if (!local) std::printf("[loop] a key without the board's answers is asked %d times\n", asks);
    }
}

// ===========================================================================================================
// Moves that come after the asking
// ===========================================================================================================

namespace {

/// A key that is asked under the moves d1 and then given d2: its overview's "After the last closing". Two
/// motions add up. The engine's struck key in blocks of 8 goes through the block with d1, hammer, felts,
/// damper and all; and beside it the strings alone go from rest with d2 - d1, by small steps, under a
/// felt as the loop reckons with it. The hammer has only seen the first.
struct AfterAsking {
  AfterAsking(const Keys& keys, const std::vector<Motion>& start)
      : key(keys.sources[0], 0), n(key.key.rows()), first(keys, start) {
    std::size_t bytes = 0;
    for (const auto& made : keys.made) bytes += kD * PairBody::required_bytes(made->string.bank().modes());
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    for (int q = 0; q < n; ++q) {
      const KeyString& of = *keys.made[at(q / kD)];
      bodies.push_back(std::make_unique<PairBody>());
      REQUIRE(bodies.back()->init(*arena, of.string.bank().modes()) == Status::ok);
      REQUIRE(bodies.back()->build(of.string, of.string, of.steps, kT) == Status::ok);
      place.push_back(start[at(q / kD)].place[at(q % kD)]);
      speed.push_back(start[at(q / kD)].speed[at(q % kD)]);
      state.push_back(first.state(first.rows.row(q / kD, q % kD)));
    }
  }
  /// Partial k of row q, its place and its speed in `state`.
  double& at_place(int q, int k) { return state[at(q)][at(bdsm::pair_place(k) + q % kD)]; }
  double& at_speed(int q, int k) { return state[at(q)][at(bdsm::pair_speed(k) + q % kD)]; }

  /// A block: the rows' moves [q][32], the damper's share, a blow before sample `when` if speed_mps > 0.
  /// Afterwards pull[q][32] is what the key pulls under d1.
  void block(const std::vector<double>& d1, const std::vector<double>& d2, double share, LoopDampers loop,
             int when, double speed_mps) {
    // 1. The struck key from its state, in four blocks of 8.
    auto& spine = key.key;
    std::array<double, SteppedKey::Key::kMaxStrings> u{}, v{};
    for (int q = 0; q < n; ++q) {
      u[at(q)] = place[at(q)], v[at(q)] = speed[at(q)];
      for (int k = 0; k < bodies[at(q)]->partials(); ++k)
        spine.string(q / kD, q % kD).set_state(k, at_place(q, k), at_speed(q, k));
    }
    key.press(share);
    spine.enter(u.data(), v.data(), key.source.hammer.gap_m.data());
    if (flying) spine.fly(hammer_speed, compression.data());
    pull.assign(at(n, 0), 0.0);
    for (int m = 0; m < kB; ++m) {
      const int eighth = m % SteppedKey::kEight;
      if (m > 0 && eighth == 0) {
        key.press(share);
        spine.open(v.data());
      }
      if (speed_mps > 0.0 && m == when) {
        key.press(share = 0.0);
        spine.strike(speed_mps);
      }
      spine.before(eighth);
      for (int q = 0; q < n; ++q) {
        const PairBody& body = *bodies[at(q)];
        const double d = d1[at(q, m)];
        pull[at(q, m)] = spine.string(q / kD, q % kD).row_push(eighth) + body.first_answer() * d +
                         body.spring() * (u[at(q)] + 0.5 * kT * v[at(q)]);
        key.moves[at(q)][at(eighth)] = d;
        u[at(q)] += kT * (v[at(q)] + 0.5 * d);
        v[at(q)] += d;
      }
      spine.after(eighth);
      if (spine.clear(key.source.hammer.catch_m)) (void)spine.stop();
      if (eighth == SteppedKey::kEight - 1) spine.close();
    }
    flying = spine.thrown();
    hammer_speed = spine.speed();
    // 2. The strings from rest with the difference, and both together. The felts are nearer to the
    //    strings or farther from them by the way of the strike points.
    for (int c = 0; c < spine.felts(); ++c) compression[at(c)] = spine.compression(c);
    for (int q = 0; q < n; ++q) {
      PairBody& body = *bodies[at(q)];
      const std::vector<double> rest(state[at(q)].size(), 0.0);
      body.begin_walk(rest.data(), q % kD);
      double more_u = 0.0, more_v = 0.0;
      const double felt = loop == LoopDampers::down ? key.source.string[at(q / kD)].damper : 0.0;
      for (int m = 0; m < kB; ++m) (void)body.walk(d2[at(q, m)] - d1[at(q, m)], felt, more_u, more_v);
      place[at(q)] = u[at(q)] + more_u;
      speed[at(q)] = v[at(q)] + more_v;
      const auto& string = *key.source.string[at(q / kD)].direction[at(q % kD)];
      double way = string.psi(key.source.hammer.port) * more_u;
      for (int k = 0; k < body.partials(); ++k) {
        at_place(q, k) = spine.string(q / kD, q % kD).position(k) + body.walk_position(k);
        at_speed(q, k) = spine.string(q / kD, q % kD).velocity(k) + body.walk_velocity(k);
        way += string.bank().weight(key.source.hammer.port, k) * body.walk_position(k);
      }
      compression[at(q / kD)] += key.source.hammer.share[at(q / kD)][at(q % kD)] * way;
    }
  }
  SteppedKey key;
  int n;
  Stepped first;  ///< only for the first motion's layout
  std::unique_ptr<bdsm::HeapArena> arena;
  std::vector<std::unique_ptr<PairBody>> bodies;  ///< [q]
  std::vector<std::vector<double>> state;         ///< [q]: laid out as a pair, its own direction's numbers
  std::vector<double> place, speed;               ///< [q]
  std::vector<double> pull;                       ///< [q][32]
  bool flying = false;
  double hammer_speed = 0.0;
  std::array<double, 3> compression{};
};

}  // namespace

// Claim: a key pulls what the board was told, r + z * d + dr, under the moves that it was asked with and
// under those that come after; its strings, its hammer and its felts are then where the overview of
// loop_key.hpp says. Method: a key by itself on rows that are moved by hand; it is asked under one set of
// moves and given another one, which is off by a tenth; a blow in the second block; both loops; dampers
// up, half down, at rest, and falling on the strings while the hammer is there.
TEST_CASE("struck keys: it pulls what the board was told", "[loop][key]") {
  for (const auto& [notes, points, steps] : {std::tuple{std::vector<int>{45, 46}, 2, 0},
                                             {std::vector<int>{84}, 2, 5},
                                             {std::vector<int>{93, 94}, 0, 0}})
    for (const LoopDampers which : {LoopDampers::up, LoopDampers::down})
      for (const double after : {0.0, 0.4, 1.0}) {
        const Keys keys({{notes, points, steps, true}});
        const std::vector<Motion> start = struck(keys, 43);
        bdsm::HeapArena arena(LoopStrings::required_bytes(keys.sources));
        std::vector<bdsm::la::Dd> scratch(LoopStrings::scratch(keys.sources));
        LoopStrings s;
        REQUIRE(s.init(arena, keys.sources) == Status::ok);
        REQUIRE(s.build(keys.sources, kT, scratch) == Status::ok);
        for (int i = 0; i < s.strings(); ++i) s.set_state(i, start[at(i)].state.data(), {}, {});
        AfterAsking want(keys, start);
        std::vector<double> z(s.rows().numbers());
        s.answers(which, z.data());

        std::mt19937_64 rng(44);
        const int n = s.rows().count(), blocks = 14;
        std::vector<std::vector<double>> moves;
        for (int r = 0; r < 2 * n; ++r) moves.push_back(blockrig::bridge_moves(rng, blocks * kB));
        const bool damped = points > 0;
        double most = 0.0, off = 0.0, off_state = 0.0, off_felt = 0.0, said = 0.0;
        int near = 0, let_go = 0;
        // Every felt is a millimeter away from its string.
        const auto away = [&s] {
          bool all = true;
          for (int c = 0; c < s.strings(); ++c) all &= s.hammer(0).spine().compression(c) < -1e-3;
          return all;
        };
        for (int k = 0; k < blocks; ++k) {
          const double share = !damped ? 0.0 : k < 2 ? 1.0 : k < 4 ? 0.0 : after;
          const bool was_away = k > 1 && away();
          s.set_damper(0, share);
          if (k == 1) REQUIRE(s.strike(0, 13, 3.0));
          // The key's rows are its strings' up and across in turn, the contract's all up and then all
          // across.
          std::vector<double> d1(z.size()), d2(z.size()), of1(z.size()), of2(z.size());
          for (int q = 0; q < n; ++q)
            for (int m = 0; m < kB; ++m) {
              const int r = s.rows().row(q / kD, q % kD);
              const double x = moves[at(q)][at(k, m)], y = 0.1 * moves[at(n + q)][at(k, m)];
              d1[at(r, m)] = of1[at(q, m)] = x;
              d2[at(r, m)] = of2[at(q, m)] = x + y;
            }
          s.use_loop(which);
          for (int u = 0, units = s.begin(LoopPhase::pulls); u < units; ++u) s.run_unit(LoopPhase::pulls, u);
          const bool in = s.struck(0);
          // The calm strings have their own test: here the reference follows them from the blow on.
          if (k == 1)
            for (int q = 0; q < n; ++q) {
              std::vector<double> now(at(bdsm::pair_state_size(s.string(q / kD).partials())));
              s.free_state(q / kD, now.data());
              want.state[at(q)] = std::move(now);
              want.place[at(q)] = s.string(q / kD).place(q % kD);
              want.speed[at(q)] = s.string(q / kD).speed(q % kD);
            }
          for (int round = 0; round < 2; ++round) {  // asked again with the same moves it says the same
            const std::vector<double> before(s.deviations(), s.deviations() + z.size());
            s.give_moves(d1.data());
            for (int u = 0, units = s.begin(LoopPhase::deviation); u < units; ++u)
              s.run_unit(LoopPhase::deviation, u);
            if (round == 1 && in) CHECK(std::equal(before.begin(), before.end(), s.deviations()));
          }
          if (in) {
            ++near;
            want.block(of1, of2, share, which, 13, k == 1 ? 3.0 : 0.0);
            for (int q = 0; q < n; ++q) {
              const int r = s.rows().row(q / kD, q % kD);
              for (int m = 0; m < kB; ++m) {
                double told = s.pulls()[at(r, m)] + s.deviations()[at(r, m)];
                for (int l = 0; l <= m; ++l) told += z[at(r, l)] * d1[at(r, m - l)];
                most = std::max(most, std::fabs(want.pull[at(q, m)]));
                off = std::max(off, std::fabs(told - want.pull[at(q, m)]));
              }
            }
          }
          s.give_moves(d2.data());
          for (int u = 0, units = s.begin(LoopPhase::finish); u < units; ++u)
            s.run_unit(LoopPhase::finish, u);
          if (!in) continue;
          for (int q = 0; q < n; ++q) {
            const PairBody& body = s.string(q / kD).body();
            std::vector<double> now(at(bdsm::pair_state_size(body.partials())));
            s.free_state(q / kD, now.data());
            double all = 0.0, apart = 0.0;
            for (int j = 0; j < body.partials(); ++j)
              for (const auto& [i, by] :
                   {std::pair{bdsm::pair_place(j) + q % kD, body.stiffness(j)},
                    std::pair{bdsm::pair_speed(j) + q % kD, body.source().mass[at(j)]}}) {
                all += by * std::pow(want.state[at(q)][at(i)], 2);
                apart += by * std::pow(now[at(i)] - want.state[at(q)][at(i)], 2);
              }
            off_state = std::max(off_state, std::sqrt(apart / all));
          }
          CHECK(s.struck(0) == want.flying);
          // The hammer has let go and no felt presses: the strings are as free as the loop "up" has them.
          // So r is all that they pull of themselves, and beyond r + z * d there is nothing to say.
          if (was_away && away() && which == LoopDampers::up && share == 0.0) {
            ++let_go;
            for (int q = 0; q < n; ++q)
              for (int m = 0; m < kB; ++m)
                said = std::max(said, std::fabs(s.deviations()[at(s.rows().row(q / kD, q % kD), m)]));
          }
          if (s.struck(0))
            for (int c = 0; c < s.strings(); ++c)
              off_felt =
                  std::max(off_felt, std::fabs(s.hammer(0).spine().compression(c) - want.compression[at(c)]));
        }
        INFO("note " << notes[0] << ", loop " << static_cast<int>(which) << ", the damper falls with "
                     << after);
        CHECK(near >= 2);
        CHECK(off < 1e-11 * most);
        CHECK((which == LoopDampers::down || (damped && after > 0.0) || let_go >= 2));
        CHECK(said < 1e-11 * most);
        CHECK(off_state < 1e-11);
        CHECK(off_felt < 1e-14);  // meters
      }
}

// ===========================================================================================================
// The lists
// ===========================================================================================================

// Claim: the order of the units leaves every bit as it is, and struck keys stand where rows_of_unit()
// says. Method: the first case's playing twice, once with the units of every list of the strings
// shuffled.
TEST_CASE("struck keys: whoever runs the units", "[loop][key]") {
  const Keys& keys = small_piano(GENERATE(false, true));
  const std::vector<Motion> start = struck(keys, 45);
  Loop a(keys), b(keys);
  b.shuffled = true;
  int differ = 0, struck_units = 0;
  for (Loop* x : {&a, &b}) x->start(start);
  for (int k = 0; k < kBlocks; ++k) {
    for (Loop* x : {&a, &b}) {
      strike(x->strings, k);
      x->play(2);
    }
    // The struck keys' units first, each with all rows of its key; the calm rows in sixteens; none twice.
    std::vector<int> rows;
    for (int u = 0, units = a.strings.begin(LoopPhase::deviation); u < units; ++u) {
      int first = 0, count = 0;
      a.strings.rows_of_unit(u, first, count);
      for (int i = first; i < first + count; ++i) rows.push_back(a.strings.irregular_rows()[i]);
      if (u >= a.strings.census().struck) continue;
      struck_units +=
          a.strings.struck(0) || a.strings.struck(1) || a.strings.struck(3) || a.strings.struck(4);
    }
    CHECK(static_cast<int>(rows.size()) == a.strings.irregular());
    std::sort(rows.begin(), rows.end());
    CHECK(std::adjacent_find(rows.begin(), rows.end()) == rows.end());
    differ += !std::equal(a.board.moves(), a.board.moves() + a.strings.rows().numbers(), b.board.moves());
    for (Loop* x : {&a, &b}) {
      tell(x->strings, k);
      x->finish();
    }
    differ +=
        !std::equal(a.strings.pulls(), a.strings.pulls() + a.strings.rows().numbers(), b.strings.pulls());
  }
  CHECK(differ == 0);
  CHECK(struck_units > 50);
  CHECK_FALSE(a.energy() != b.energy());
}

// ===========================================================================================================
// Clear, refusals, memory
// ===========================================================================================================

// Claim: clear() ends all hammers, on their way and about to be thrown, and the piano then plays as new,
// bit for bit. Method: a playing on new strings, and the same after a clear() with three hammers near and
// one thrown.
TEST_CASE("struck keys: clear", "[loop][key]") {
  const Keys& keys = small_piano(GENERATE(false, true));
  const std::vector<Motion> start = struck(keys, 46);
  const auto playing = [&](Loop& loop, int blocks) {
    std::vector<double> all;
    loop.start(start);
    for (int k = 0; k < blocks; ++k) {
      strike(loop.strings, k);
      loop.play(1);
      all.insert(all.end(), loop.board.forces(), loop.board.forces() + loop.strings.rows().numbers());
      tell(loop.strings, k);
      loop.finish();
    }
    return all;
  };
  Loop loop(keys);
  const std::vector<double> first = playing(loop, 50);
  (void)playing(loop, 5);
  CHECK(loop.strings.census().struck >= 4);
  REQUIRE(loop.strings.strike(0, 3, 2.0));
  loop.strings.clear();
  loop.board.clear();
  loop.run_all(DenseBoard::kFar);
  CHECK(loop.strings.census().asleep == keys.strings());
  CHECK(loop.energy() == 0.0);
  CHECK((loop.strings.struck_keys().empty() && loop.strings.brought() == 0.0));
  for (const int k : {0, 1, 3, 4}) {
    const LoopKey& hammer = loop.strings.hammer(k);
    CHECK_FALSE((loop.strings.struck(k) || hammer.near()));
    CHECK((hammer.catches().empty() && hammer.brought() == 0.0));
  }
  for (int k = 0; k < 4; ++k) loop.strings.set_damper(k, 1.0);
  CHECK(playing(loop, 50) == first);
}

// Claim: strike() and build() refuse what loop_strings.hpp and loop_key.hpp say they do, and the audio
// path does not allocate.
TEST_CASE("struck keys: refusals, memory, and nothing allocates", "[loop][key][rt]") {
  const Keys& keys = small_piano();
  const std::vector<LoopKeySource>& good = keys.sources;
  const std::size_t bytes = LoopStrings::required_bytes(good);
  REQUIRE(bytes > 0);
  CHECK(LoopKey::required_bytes(good[1]) > 0);
  CHECK(LoopKey::required_bytes(good[2]) == 0);  // no hammer
  bdsm::HeapArena arena(bytes);
  std::vector<bdsm::la::Dd> scratch(LoopStrings::scratch(good));
  LoopStrings s;
  REQUIRE(s.init(arena, good) == Status::ok);
  CHECK(arena.used() == bytes);

  // 1. Hammers that are none.
  const auto refused = [&](auto&& change) {
    std::vector<LoopKeySource> bad = good;
    change(bad[1].hammer);
    CHECK(s.build(bad, kT, scratch) == Status::invalid_argument);
  };
  refused([](auto& h) { h.port = -1; });
  refused([](auto& h) { h.port = 7; });
  refused([](auto& h) { h.port = 1; });  // that is the damper's
  refused([](auto& h) { h.y0 = 0.0; });
  refused([](auto& h) { h.felt.k = 0.0; });
  refused([](auto& h) { h.soft.alpha = 0.5; });
  refused([](auto& h) { h.catch_m = std::nan(""); });
  refused([](auto& h) { h.gap_m[2] = std::nan(""); });
  refused([](auto& h) { h.share[1][0] = std::nan(""); });
  REQUIRE(s.build(good, kT, scratch) == Status::ok);

  // 2. Blows that are none.
  CHECK_FALSE(s.strike(2, 0, 1.0));  // no hammer
  CHECK_FALSE(s.strike(1, -1, 1.0));
  CHECK_FALSE(s.strike(1, 32, 1.0));
  CHECK_FALSE(s.strike(1, 0, 0.0));
  CHECK_FALSE(s.strike(1, 0, std::nan("")));
  CHECK(s.strike(1, 9, 1.0));
  CHECK_FALSE(s.strike(1, 8, 1.0));  // before the last one
  for (int i = 1; i < LoopKey::kMostThrows; ++i) CHECK(s.strike(1, 9, 1.0));
  CHECK_FALSE(s.strike(1, 10, 1.0));
  s.clear();

  // 3. The audio path, watched: the playing of the first case, on rows that are moved by hand.
  const std::vector<Motion> start = struck(keys, 47);
  std::mt19937_64 rng(48);
  std::vector<double> d(s.rows().numbers());
  for (int r = 0; r < s.rows().count(); ++r) {
    const auto moves = blockrig::bridge_moves(rng, kB);
    std::copy(moves.begin(), moves.end(), d.begin() + r * kB);
  }
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  for (int i = 0; i < s.strings(); ++i) s.set_state(i, start[at(i)].state.data(), {}, {});
  s.give_moves(d.data());
  int thrown = 0, caught = 0;
  for (int k = 0; k < kBlocks; ++k) {
    for (const Blow& blow : kBlows)
      if (blow.block == k) thrown += s.strike(blow.key, blow.sample, blow.speed, blow.una_corda);
    s.use_loop(s.choose_loop());
    for (const LoopPhase phase :
         {LoopPhase::pulls, LoopPhase::deviation, LoopPhase::deviation, LoopPhase::finish}) {
      const int units = s.begin(phase);
      for (int u = 0; u < units; ++u) s.run_unit(phase, u);
    }
    each_catch(s, [&](int, const LoopKey::Catch&) { ++caught; });
    tell(s, k);
  }
  s.clear();
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(thrown == static_cast<int>(kBlows.size()));
  CHECK(caught > 12);
}
