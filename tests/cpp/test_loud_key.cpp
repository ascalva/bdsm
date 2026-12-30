// -- Tests / LoudKey: loud strings in the closed loop, against the same strings solved sample by sample -----
// OBJECT:    junctions/loud_key.hpp where it is used, in LoopStrings: the strings of some keys with their
//            stretch, and hammers, on a small board that is solved exactly (dense_board.hpp).
// INVARIANT: the reference (Stepped, in loop_rig.hpp) solves strings, stretches and board together in every
//            sample and shares no code with the pass. Under a hammer it has no stretch. There a second pass
//            takes its place (Again), made in the test and told the bridge's last moves; and the hammer's
//            speed and way, by its mass.
// ENFORCED:  by construction.
// SEE:       loud_key.hpp (the overview); test_loud_string.cpp (the pass itself, written out);
//            test_loop_strings.cpp, test_loop_key.cpp (the same strings without a stretch).
//
// What could go wrong, and which case would show it:
//
//   a pass that reckons with other moves of the bridge than     "a string by itself", "under a hammer"
//   it will make; a motion that does not take what the pass
//   has found; a rod that is moved twice, or not at all
//   a felt that does not go along with its string, or whose     "under a hammer"
//   force is not the one that brakes the hammer; a key that
//   is asked ahead and reckons with other moves than it gets
//   a tone that hangs on where in a block the blow falls        "where in a block a blow falls"
//   a top string that is driven by its own kicks                "quick hard blows at the top"
//   strings that disturb each other more than they should       "several strings"
//   energy out of nothing, in any block, whatever is played     "the books"
//   a ledger that takes too much, too little, or the wrong      "the ledger's law"
//   root
//   a struck key that is asked twice, or by nobody              "asked ahead or after a closing"
//   a string that is loud for too long or too late              "who is loud"
//   more passes than a block has room for; room that nobody     "no room for all"
//   uses; the wrong strings in it
//   a quiet string that plays as if it were loud, or as if    "quiet strings", "what a quiet string keeps"
//   it had no stretch at all
//   bits that depend on the threads; a rest that is none        "whoever runs the units", "clear"
//   a key made of nonsense; an allocation                       "refusals, memory, and nothing allocates"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/junctions/loud_key.hpp"
#include "bdsm/junctions/loud_string.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/rt/arena.hpp"

#include "loop_rig.hpp"
#include "rt_probe.hpp"

namespace {

using namespace looprig;
using bdsm::kLoopAxes;
using bdsm::LoudKey;
using bdsm::LoudString;
using bdsm::pair_place;
using bdsm::pair_speed;
using enum Keys::Along;

// ===========================================================================================================
// Against the reference
// ===========================================================================================================

/// How far the loop is off from the reference: the largest difference in a sample and row, and the largest
/// number there; of the bridge's moves and of the forces.
struct Off {
  double d = 0.0, most_d = 0.0;
  double e = 0.0, most_e = 0.0;
};
/// A block of both. The loop has yet to finish it.
void play(Loop& loop, Stepped& stepped, Off& off) {
  loop.play();
  for (int m = 0; m < kB; ++m) {
    stepped.sample();
    for (int r = 0; r < stepped.n; ++r) {
      off.most_d = std::fmax(off.most_d, std::fabs(stepped.d[at(r)]));
      off.most_e = std::fmax(off.most_e, std::fabs(stepped.e[at(r)]));
      off.d = std::fmax(off.d, std::fabs(loop.board.moves()[at(r, m)] - stepped.d[at(r)]));
      off.e = std::fmax(off.e, std::fabs(loop.board.forces()[at(r, m)] - stepped.e[at(r)]));
    }
  }
}
/// The energy of the difference of all strings' motions across from the reference's over that of the
/// motions, and the root of it. first: the strings from this one on.
double all_apart(const LoopStrings& strings, const Stepped& stepped, int first = 0) {
  double all = 0.0, off = 0.0;
  for (int s = first; s < strings.strings(); ++s) {
    const PairBody& body = strings.string(s).body();
    std::vector<double> state(at(bdsm::pair_state_size(body.partials())));
    strings.free_state(s, state.data());
    for (int t = 0; t < kD; ++t) {
      const std::vector<double> want = stepped.state(stepped.rows.row(s, t));
      for (int n = 0; n < body.partials(); ++n)
        for (const auto& [j, by] : {std::pair{pair_place(n) + t, body.stiffness(n)},
                                    std::pair{pair_speed(n) + t, body.source().mass[at(n)]}}) {
          all += by * want[at(j)] * want[at(j)];
          off += by * (state[at(j)] - want[at(j)]) * (state[at(j)] - want[at(j)]);
        }
    }
  }
  return std::sqrt(off / all);
}

// Claim: a loud string that has the bridge for itself goes through every block as the string that is solved
// with it sample by sample: the bridge's moves, the forces, and the motions of the string and of its rod
// when the block is over. In its first block it pays for its stretch, and never again. Method: 100 blocks,
// each of which the reference begins where the loop stands. Strings that are rods of their own, with 16
// partials along that take part and with fewer, down to one that has none.
TEST_CASE("loud key: a string by itself is the one solved sample by sample", "[loop][loud_key]") {
  const int note = GENERATE(21, 28, 33, 45, 60, 84);
  CAPTURE(note);
  const Keys keys({{{note}, 0, 0, false, each, true}});
  const std::vector<Motion> start = struck(keys, 51, note < 84 ? 1.0 : 4.0);
  Loop loop(keys);
  Stepped stepped(keys, start);
  loop.start(start);
  REQUIRE(loop.strings.census().loud == 1);
  const double held = loop.energy();
  loop.play();
  loop.finish();
  const double paid = loop.strings.stretch(0).paid();
  Off off;
  double off_state = 0.0;
  for (int k = 0; k < 100; ++k) {
    REQUIRE(loop.strings.census().loud == 1);
    go_on_from(stepped, loop);
    play(loop, stepped, off);
    loop.finish();
    off_state = std::fmax(off_state, motions_apart(loop.strings, stepped));
  }
  std::printf(
      "[loud key] note %d by itself, %d partials along: moves off by %.1e, forces by %.1e, motions by %.1e; "
      "in its first block it paid %.1e of the energy\n",
      note, loop.strings.stretch(0).string(0).along(), off.d / off.most_d, off.e / off.most_e, off_state,
      paid / held);
  CHECK(off.d < 1e-11 * off.most_d);
  CHECK(off.e < 1e-11 * off.most_e);
  CHECK(off_state < 1e-11);
  CHECK(loop.strings.stretch(0).paid() == paid);
}

// Claim: the same holds if other strings of its key swing beside it, but softly: what they pull is known
// before the board closes its loop, also what they lean on it with. Method: the first case's, with the
// reference's quiet strings not stretched, and a steady pull where they lean. One key whose strings are three
// rods, one whose strings are one.
TEST_CASE("loud key: a loud string among quiet ones of its key", "[loop][loud_key]") {
  const bool rods = GENERATE(false, true);
  CAPTURE(rods);
  const Keys keys({{{38, 39, 40}, 0, 0, false, rods ? each : one, true}});
  std::vector<Motion> start = struck(keys, 52);
  for (const int quiet : {0, 2})
    for (double& x : start[at(quiet)].state) x *= 1e-3;
  Loop loop(keys);
  Stepped stepped(keys, start);
  stepped.stretched.erase(stepped.stretched.begin() + 2);
  stepped.stretched.erase(stepped.stretched.begin());
  loop.start(start);
  loop.play();
  loop.finish();
  Off off;
  double off_state = 0.0;
  int leaning = 0;
  for (int k = 0; k < 60; ++k) {
    std::fill(stepped.leant.begin(), stepped.leant.end(), 0.0);
    for (int i = 0; i < 3; ++i) {
      REQUIRE((loop.strings.stretch(0).level(i) > 0.0) == (i == 1));
      // One rod for all is the middle string's.
      stepped.leant[at(stepped.rows.row(rods ? i : 1, kD))] += loop.strings.stretch(0).leans(i);
    }
    leaning += loop.strings.census().leaning;
    go_on_from(stepped, loop);
    play(loop, stepped, off);
    loop.finish();
    off_state = std::fmax(off_state, motions_apart(loop.strings, stepped, 1));
  }
  std::printf(
      "[loud key] among quiet ones%s, of which %.1f lean: moves off by %.1e, forces by %.1e, motions by "
      "%.1e\n",
      rods ? ", rods of their own" : "", leaning / 60.0, off.d / off.most_d, off.e / off.most_e, off_state);
  CHECK(leaning > 0);
  CHECK(off.d < 1e-11 * off.most_d);
  CHECK(off.e < 1e-11 * off.most_e);
  CHECK(off_state < 1e-10);
}

// Claim: strings that are loud together do not hear in time what the stretches of the others do to the
// bridge, and that costs little. Method: nine strings of four keys. Once every block from the same start; and
// once 100 blocks by themselves, with a second reference beside them that has no stretch, to see how much it
// does. The board here is lighter than any soundboard, and its rows feel each other in all directions alike.
TEST_CASE("loud key: several strings", "[loop][loud_key]") {
  const Keys keys({{{23, 24}, 0, 0, false, each, true},
                   {{33, 34}, 0, 0, false, each, true},
                   {{57, 58, 59}, 0, 0, false, one, true},
                   {{76, 77}, 0, 0, false, one, true}});
  const std::vector<Motion> start = struck(keys, 53);
  Loop loop(keys);
  Stepped stepped(keys, start), alone(keys, start), calm(keys, start);
  calm.stretched.clear();
  loop.start(start);
  const int loud = loop.strings.census().loud;
  loop.play();
  loop.finish();
  // Here the stretches have been paid for, and the others start.
  go_on_from(alone, loop);
  go_on_from(calm, loop);
  Off off;
  double in_a_block = 0.0;
  const double paid = loop.strings.stretch(0).paid();
  for (int k = 0; k < 100; ++k) {
    go_on_from(stepped, loop);
    play(loop, stepped, off);
    loop.finish();
    in_a_block = std::fmax(in_a_block, all_apart(loop.strings, stepped));
    for (int m = 0; m < kB; ++m) alone.sample(), calm.sample();
  }
  std::printf(
      "[loud key] %d of 9 strings loud: in a block moves off by %.1e, forces by %.1e, motions by %.1e; after "
      "100 blocks by %.1e, without a stretch by %.1e; energy %.5f of the reference's, of it %.1e taken by a "
      "ledger\n",
      loud, off.d / off.most_d, off.e / off.most_e, in_a_block, all_apart(loop.strings, alone),
      all_apart(loop.strings, calm), loop.energy() / alone.energy(),
      (loop.strings.stretch(0).paid() - paid) / alone.energy());
  CHECK(loud >= 7);
  CHECK(in_a_block < 0.02);
  CHECK(all_apart(loop.strings, alone) < 0.3 * all_apart(loop.strings, calm));
}

// ===========================================================================================================
// Under a hammer
// ===========================================================================================================

/// A string of a loop once more: what its pass would pull had it known the bridge's moves.
struct Again {
  Again(const Keys& keys, const LoopStrings& strings, int key, int string_of_it)
      : k(key), i(string_of_it), s(string_of_it) {
    for (int j = 0; j < key; ++j) s += keys.sources[at(j)].unisons;
    const LoopKeySource& source = keys.sources[at(key)];
    const bdsm::LoopStringSource& string = source.string[at(i)];
    const LoopString& x = strings.string(s);
    own = strings.stretch(k).own_rods();
    rod = s;
    while (strings.along(rod) == nullptr) ++rod;
    if (!own && strings.along(s) == nullptr) rod = s - i + source.unisons / 2;
    std::vector<double> strike;
    for (int n = 0; n < x.partials(); ++n)
      strike.push_back(string.direction[0]->bank().weight(source.hammer.port, n));
    share = source.hammer.share[at(i)];
    const int k_along = own ? strings.along(s)->partials() : 0;
    arena = std::make_unique<bdsm::HeapArena>(LoudString::required_bytes(x.partials(), k_along));
    REQUIRE(loud.init(*arena, x.partials(), k_along) == Status::ok);
    REQUIRE(loud.build({.across = &x.body(),
                        .along = own ? &strings.along(s)->body() : nullptr,
                        .strike = strike,
                        .stretch_n = string.stretch_n,
                        .length_m = string.length_m}) == Status::ok);
  }
  /// Before the block: how the string moves.
  void begin(const LoopStrings& strings) {
    const LoopString &x = strings.string(s), &r = *strings.along(rod);
    state.assign(at(bdsm::pair_state_size(x.partials())), 0.0);
    along.assign(at(bdsm::pair_state_size(r.partials())), 0.0);
    strings.free_state(s, state.data());
    r.free_state(along.data());
    from = {.state = state.data(),
            .place = {x.place(0), x.place(1)},
            .speed = {x.speed(0), x.speed(1)},
            .along = along.data(),
            .along_place = r.place(0),
            .along_speed = r.speed(0)};
  }
  /// When its sound stands: by how much the pulls in the loop are off, over the largest of them.
  double off(const Loop& loop) {
    std::array<std::array<double, 32>, kLoopAxes> pulls{};
    LoudString::Block block;
    for (int t = 0; t < kLoopAxes; ++t) {
      block.moves[at(t)] = loop.board.moves() + at(loop.strings.rows().row(t < kD ? s : rod, t), 0);
      block.pulls[at(t)] = pulls[at(t)].data();
    }
    block.felt = loop.strings.hammer(k).felt_force(i), block.share = share;
    loud.pass(from, block);
    double most = 0.0, apart = 0.0;
    for (int t = 0; t < kLoopAxes; ++t)
      for (int m = 0; m < kB; ++m) {
        most = std::fmax(most, std::fabs(pulls[at(t)][at(m)]));
        apart = std::fmax(apart, std::fabs(pulls[at(t)][at(m)] - loop.strings.stretch(k).pulls(i, t)[m]));
      }
    return most > 0.0 ? apart / most : 0.0;
  }
  int k, i, s, rod = 0;  ///< key, its string, the string's number, and that of the string whose rod it is on
  bool own = false;
  std::array<double, kD> share{};
  std::unique_ptr<bdsm::HeapArena> arena;
  LoudString loud;
  std::vector<double> state, along;
  LoudString::Motion from;
};

/// Where key k's hammer is, as its felt on string i sees it: how far it is pressed, less what the string's
/// strike point has done for that [m].
double hammer_place(const Keys& keys, const LoopStrings& strings, int k, int s, int i) {
  const LoopKeySource& source = keys.sources[at(k)];
  const auto& string = *source.string[at(i)].direction[0];
  std::vector<double> state(at(bdsm::pair_state_size(string.bank().modes())));
  strings.free_state(s, state.data());
  double way = strings.hammer(k).spine().compression(i);
  for (int t = 0; t < kD; ++t) {
    double place = string.psi(source.hammer.port) * strings.string(s).place(t);
    for (int n = 0; n < string.bank().modes(); ++n)
      place += string.bank().weight(source.hammer.port, n) * state[at(pair_place(n) + t)];
    way -= source.hammer.share[at(i)][at(t)] * place;
  }
  return way;
}

// Claim: when a struck key has been asked until it has nothing new to say, each of its strings has gone
// through its pass by the moves that the bridge makes and by the felt's force, whether it is alone under the
// hammer or not. (To some millionths: the bridge's last moves have in them, too, what the string's own pull
// across at a sample's end does to it along the string, and a pass has that a sample later: loud_string.hpp,
// "The end's moves".) The felts' forces are what brakes the hammer, and what a stretch does to a strike point
// is done to the felt there, not to the hammer. Asked once after a closing, a string by itself knows all of
// that, too; among others a pass is off by what their stretches do. Asked ahead of the closing it is the same
// in the first block. Later a string is also off by what others pull that the bridge has set going, for this
// board takes nothing for granted. Method: Again; the hammer's change of speed times its mass; and its way in
// the blocks in which no felt pushes, which is its speed times the time. Another key swings beside the struck
// one. Asked ahead that one is struck, too, or nobody would be: its strings lie still, and its hammer creeps
// up to them and moves nobody.
TEST_CASE("loud key: under a hammer", "[loop][loud_key]") {
  constexpr double kCreeps = 1e-9;  // [m/s]
  const bool several = GENERATE(false, true);
  CAPTURE(several);
  // A string by itself, or three; and the other key, without a hammer or with one that creeps.
  const std::vector<Keys::Key> single{{{28}, 2, 0, true, each, true}, {{33, 34}}};
  const std::vector<Keys::Key> three{{{57, 58, 59}, 2, 0, true, one, true}, {{33, 34}}};
  const std::vector<Keys::Key> single_ahead{{{28}, 2, 0, true, each, true},
                                            {{33, 34}, 2, 0, true, each, true}};
  const std::vector<Keys::Key> three_ahead{{{57, 58, 59}, 2, 0, true, one, true},
                                           {{33, 34}, 2, 0, true, each, true}};
  for (const auto& [who, asks] :
       {std::pair{Asks::all, 40}, std::pair{Asks::all, 1}, std::pair{Asks::ahead, 40}}) {
    const bool ahead = who == Asks::ahead;
    const Keys keys(ahead ? several ? three_ahead : single_ahead : several ? three : single);
    const double mass = kT / keys.sources[0].steps / keys.sources[0].hammer.y0;
    Loop loop(keys);
    loop.strings.ask(who);
    std::vector<Motion> start = struck(keys, 54);
    for (std::size_t s = at(keys.sources[0].unisons); s < start.size() && ahead; ++s) {
      std::fill(start[s].state.begin(), start[s].state.end(), 0.0);
      start[s].place = start[s].speed = {};
    }
    loop.start(start);
    for (int k = 0; k < loop.strings.keys(); ++k) loop.strings.set_damper(k, 0.0);
    if (ahead) REQUIRE(loop.strings.strike(1, 0, kCreeps));
    std::vector<std::unique_ptr<Again>> again;
    for (int i = 0; i < keys.sources[0].unisons; ++i)
      again.push_back(std::make_unique<Again>(keys, loop.strings, 0, i));
    double first = 0.0, off = 0.0, braked = 0.0, pushed = 0.0, way = 0.0;
    int blocks = 0, free = 0, most_asks = 0;
    for (int k = 0; k < 60; ++k) {
      for (const auto& x : again) x->begin(loop.strings);
      const bool blow = k == 0 || k == 12 || k == 36;
      if (blow) REQUIRE(loop.strings.strike(0, 7, k == 12 ? 3.0 : 6.0));
      const bool was_near = loop.strings.struck(0);
      const double speed = was_near ? loop.strings.hammer(0).spine().speed() : 0.0;
      const double place = was_near ? hammer_place(keys, loop.strings, 0, 0, 0) : 0.0;
      loop.play(asks);
      double push = 0.0;
      if (was_near || blow) {
        ++blocks;
        most_asks = std::max(most_asks, loop.asks);
        for (const auto& x : again) {
          off = std::fmax(off, x->off(loop));
          for (int m = 0; m < kB; ++m) push += kT * loop.strings.hammer(0).felt_force(x->i)[m];
        }
        if (k == 0) first = off;
      }
      loop.finish();
      if (!was_near || blow || !loop.strings.struck(0)) continue;
      const double now = loop.strings.hammer(0).spine().speed();
      braked = std::fmax(braked, std::fabs(push + mass * (now - speed)));
      pushed = std::fmax(pushed, push);
      if (push != 0.0) continue;
      ++free;
      way = std::fmax(way, std::fabs(hammer_place(keys, loop.strings, 0, 0, 0) - place - kB * kT * now));
    }
    std::printf(
        "[loud key] %d strings under a hammer, asked %s%d times at the most: pulls off by %.1e in the first "
        "block, by %.1e at the most; the hammer's momentum by %.1e, its way by %.1e m; %d blocks, %d of them "
        "without a push\n",
        keys.sources[0].unisons, ahead ? "ahead, and after a closing " : "", most_asks, first, off,
        braked / pushed, way, blocks, free);
    CHECK((blocks > 15 && free > 3));
    CHECK((most_asks > 0) != ahead);
    if (ahead) CHECK(loop.strings.struck(1));
    const bool others = several && (ahead || asks == 1);
    CHECK((first > 0.0 && first < (others ? 0.2 : 1e-5)));
    CHECK(off < (others ? 0.2 : ahead ? 0.02 : 1e-5));
    CHECK(braked < 1e-11 * pushed);
    CHECK(way < 1e-15);
  }
}

// Claim: it does not matter where in a block a blow falls. Method: three equal strings, struck at 6 m/s at
// eight places of a block; how loud their partials are after the hammer has left, in the mean over 60 blocks:
// the first six, and all of these together. The loudest over the softest of the eight, and how much of that
// is there without a stretch.
TEST_CASE("loud key: where in a block a blow falls", "[loop][loud_key]") {
  constexpr int kShown = 6, kAfter = 60;
  for (const int note : {60, 72, 84, 96}) {
    CAPTURE(note);
    std::array<std::array<double, kShown + 1>, 2> spread{};
    for (const bool metal : {false, true}) {
      const Keys keys({{{note, note, note}, 0, 0, true, one, metal}});
      std::array<double, kShown + 1> least{}, most{};
      least.fill(1e300);
      for (int sample = 0; sample < kB; sample += 4) {
        Loop loop(keys);
        loop.strings.ask(Asks::struck);
        loop.strings.set_damper(0, 0.0);
        REQUIRE(loop.strings.strike(0, sample, 6.0));
        std::array<double, kShown + 1> level{};
        int blocks = 0, after = 0;
        for (; blocks < 200 && after < kAfter; ++blocks) {
          loop.play(1);
          loop.finish();
          if (blocks == 0 || loop.strings.struck(0)) continue;
          ++after;
          for (int s = 0; s < 3; ++s) {
            const PairBody& body = loop.strings.string(s).body();
            std::vector<double> state(at(bdsm::pair_state_size(body.partials())));
            loop.strings.free_state(s, state.data());
            for (int n = 0; n < std::min(kShown, body.partials()); ++n)
              for (int t = 0; t < kD; ++t) {
                const double q = state[at(pair_place(n) + t)], v = state[at(pair_speed(n) + t)];
                const double held = 0.5 * (body.stiffness(n) * q * q + body.source().mass[at(n)] * v * v);
                level[at(n)] += held, level[kShown] += held;
              }
          }
        }
        REQUIRE(after == kAfter);
        for (std::size_t n = 0; n < level.size(); ++n)
          least[n] = std::fmin(least[n], level[n]), most[n] = std::fmax(most[n], level[n]);
      }
      for (std::size_t n = 0; n < least.size(); ++n)
        spread[metal][n] = most[n] > 0.0 ? 10.0 * std::log10(most[n] / least[n]) : 0.0;
    }
    std::printf(
        "[loud key] note %d, struck at eight places of a block: loudest over softest %.3f dB; partial by "
        "partial",
        note, spread[1][kShown]);
    for (int n = 0; n < kShown; ++n) std::printf(" %.3f", spread[1][at(n)]);
    std::printf("; without a stretch %.3f;", spread[0][kShown]);
    for (int n = 0; n < kShown; ++n) std::printf(" %.3f", spread[0][at(n)]);
    std::printf("\n");
    CHECK(spread[1][kShown] < 0.1);
    CHECK(spread[1][0] < 0.1);
    for (int n = 1; n < 5; ++n) CHECK(spread[1][at(n)] < 0.5);
  }
}

// ===========================================================================================================
// A small piano, and what is played on it
// ===========================================================================================================

/// Five keys with hammers: A0, whose string is a rod of its own; two strings in the bass that are; three that
/// are one rod; a string in small steps of its own; and two in the treble without a damper. `metal`: they can
/// be stretched.
const Keys& small_piano(bool metal = true) {
  static const auto keys = [](bool can) {
    return Keys({{{21}, 2, 0, true, each, can},
                 {{33, 34}, 2, 0, true, each, can},
                 {{57, 58, 59}, 2, 0, true, one, can},
                 {{84}, 2, 5, true, one, can},
                 {{93, 94}, 0, 0, true, one, can}});
  };
  static const Keys with = keys(true), without = keys(false);
  return metal ? with : without;
}
/// A hammer thrown.
struct Blow {
  int block, key, sample;
  double speed;
  bool una_corda = false;
};
/// Alone and together, softly and as hard as anybody can, at a block's first sample and at its last, twice in
/// a block, while the hammer is still near, into strings that swing far already, with the una corda pedal.
const std::vector<Blow> kBlows{
    {0, 0, 14, 7.0},  {2, 1, 0, 6.0},        {2, 2, 17, 5.0},  {3, 3, 31, 6.0},  {4, 4, 5, 6.0},
    {4, 4, 20, 6.5},  {20, 2, 8, 6.0, true}, {24, 2, 3, 2.0},  {27, 2, 30, 6.0}, {40, 0, 12, 7.0},
    {41, 3, 1, 3.0},  {42, 4, 0, 5.0},       {42, 0, 31, 6.0}, {62, 1, 9, 6.0},  {62, 3, 9, 3.0, true},
    {63, 0, 22, 7.0}, {74, 0, 4, 1.0},       {74, 1, 5, 7.0},  {74, 3, 6, 2.0},  {74, 4, 7, 2.0},
    {76, 1, 0, 6.0},  {90, 2, 16, 7.0, true}};
constexpr int kBlocks = 300;

/// The share of its full strength with which each damper presses in a block: held, let go at once and slowly,
/// a pedal that is up, that is held halfway, and that goes down for good.
double share_of(int key, int block) {
  if (key == 4) return 0.0;
  if (block >= 56 && block < 70) return 0.35 + 0.05 * key;
  if (block >= 70 && block < 120) return 0.0;
  if (key == 0) return block < 30 ? 0.0 : block < 34 ? 0.25 * (block - 30) : 1.0;
  if (key == 1) return block < 45 ? 0.0 : 1.0;
  if (key == 2) return block >= 4 && block < 7 ? 0.3 : 0.0;
  return 1.0;
}
/// Tells the strings what holds in the block after `block`.
void tell(LoopStrings& strings, int block) {
  for (int k = 0; k < strings.keys(); ++k) strings.set_damper(k, share_of(k, block + 1));
}
/// The hammers of a block. Returns how many.
int strike(LoopStrings& strings, int block) {
  int thrown = 0;
  for (const Blow& blow : kBlows)
    if (blow.block == block) thrown += strings.strike(blow.key, blow.sample, blow.speed, blow.una_corda);
  return thrown;
}
/// What all of key k holds: strings, their stretch, their motion along themselves, hammer and felts [J].
double held_by(const LoopStrings& strings, const Keys& keys, int k) {
  int s = 0;
  for (int i = 0; i < k; ++i) s += keys.sources[at(i)].unisons;
  double all = strings.stretch(k).energy() + (strings.struck(k) ? strings.hammer(k).energy() : 0.0);
  for (int i = 0; i < keys.sources[at(k)].unisons; ++i, ++s) {
    for (int t = 0; t < kD && !strings.struck(k); ++t) all += strings.string(s).energy(t);
    if (strings.along(s) != nullptr) all += strings.along(s)->energy(0);
  }
  return all;
}
/// What the bridge does on key k in the block whose sound stands, by its rows' speeds at its start [J].
double work_on(const Loop& loop, const Keys& keys, int k, const std::vector<double>& speeds) {
  int s = 0;
  for (int i = 0; i < k; ++i) s += keys.sources[at(i)].unisons;
  double all = 0.0;
  for (int i = 0; i < keys.sources[at(k)].unisons; ++i)
    for (int t = 0; t < kLoopAxes; ++t) {
      const int r = loop.strings.rows().row(s + i, t);
      double v = speeds[at(r)];
      for (int m = 0; m < kB; ++m) {
        const double d = loop.board.moves()[at(r, m)];
        all -= kT * loop.board.forces()[at(r, m)] * (v + 0.5 * d);
        v += d;
      }
    }
  return all;
}
/// What the throws of the block have brought into key k less what its caught hammers have taken [J].
double thrown_into(const LoopStrings& strings, int k) {
  double all = 0.0;
  for (const int struck_now : strings.struck_keys()) {
    if (struck_now != k) continue;
    all += strings.hammer(k).brought();
    for (const LoopKey::Catch& one : strings.hammer(k).catches()) all -= one.energy;
  }
  return all;
}
/// What all ledgers have taken so far [J].
double paid(const LoopStrings& strings) {
  double all = 0.0;
  for (int k = 0; k < strings.keys(); ++k) all += strings.stretch(k).paid();
  return all;
}

// Claim: no block leaves a key more energy than it had, the bridge has done work on it and throws have
// brought, less what caught hammers have taken: strings, stretches, rods, hammer and felts together, under
// hard blows, under every kind of damper, and however often it is asked. Where the speeds cannot pay for
// that, because the string is just about to swing back, the key owes a little, and never for more than a
// block or two. The whole piano never has more than it was given. Method: 300 blocks with 22 blows; everybody
// asked until nobody has anything new to say; struck keys asked once, and no damper; and as the piano is
// played, struck keys ahead of the closing, unless there is but one.
TEST_CASE("loud key: the books", "[loop][loud_key]") {
  const Asks who = GENERATE(Asks::all, Asks::struck, Asks::ahead);
  const bool often = who == Asks::all;
  CAPTURE(who);
  const Keys& keys = small_piano();
  Loop loop(keys);
  loop.strings.ask(who);
  tell(loop.strings, -1);
  const int count = loop.strings.keys();
  double held = 0.0, most = 0.0, brought = 0.0, worst = -1.0, debt = 0.0;
  std::vector<double> allowed(at(count)), may(at(count));  // what each key may hold
  std::vector<int> owes(at(count));                        // for how many blocks now
  int thrown = 0, loud_blocks = 0, most_loud = 0, debts = 0, longest = 0, by_itself = 0, together = 0;
  int leaning = 0;
  for (int k = 0; k < kBlocks; ++k) {
    thrown += strike(loop.strings, k);
    std::vector<double> speeds;
    for (int r = 0; r < loop.strings.rows().count(); ++r) speeds.push_back(loop.host.bank.flow_now(r));
    loop.play(often ? 40 : 1);
    const std::size_t near = loop.strings.struck_keys().size();
    by_itself += near == 1, together += near > 1;
    if (who == Asks::ahead) CHECK((loop.strings.irregular() > 0) == (near == 1));
    brought += loop.strings.brought();
    double all = held;
    for (int i = 0; i < count; ++i) {
      const double given = thrown_into(loop.strings, i);
      all += given;
      may[at(i)] = allowed[at(i)] + given + work_on(loop, keys, i, speeds);
    }
    loop.finish();
    tell(loop.strings, k);
    held = loop.energy();
    most = std::fmax(most, held);
    worst = std::fmax(worst, held / all - 1.0);
    for (int i = 0; i < count; ++i) {
      const double now = held_by(loop.strings, keys, i), over = now - may[at(i)];
      allowed[at(i)] = std::fmin(now, may[at(i)]);
      const bool too_much = over > 1e-13 * most;
      debts += too_much, debt = std::fmax(debt, over / most);
      owes[at(i)] = too_much ? owes[at(i)] + 1 : 0;
      longest = std::max(longest, owes[at(i)]);
    }
    const int loud = loop.strings.census().loud;
    loud_blocks += loud > 0, most_loud = std::max(most_loud, loud);
    leaning += loop.strings.census().leaning;
  }
  std::printf(
      "[loud key] the books, asked %s: %d blows brought %.2f J; the piano at most %.1e above what it had; %d "
      "debts of a key, the largest %.1e of all energy, the longest %d blocks; loud in %d blocks, %d of 9 "
      "strings at once, and %.1f leaning in the mean; the ledgers took %.1e of all energy\n",
      often                 ? "often"
      : who == Asks::struck ? "once"
                            : "ahead",
      thrown, brought, worst, debts, debt, longest, loud_blocks, most_loud,
      static_cast<double>(leaning) / kBlocks, paid(loop.strings) / brought);
  CHECK(thrown == static_cast<int>(kBlows.size()));
  CHECK((by_itself > 10 && together > 10));
  CHECK(worst < 1e-12);
  CHECK((debts <= 10 && longest <= 2 && debt < 1e-6));
  CHECK((loud_blocks > 150 && most_loud >= 6));
  CHECK(paid(loop.strings) < 0.01 * brought);
}

// Claim: by the rule `ahead` struck keys whose strings can be stretched are asked ahead of the closing if
// there are several, and after it if there is one; those without a stretch always after it; and no other row
// is asked. Every hammer flies, and comes back, and nothing comes from nowhere, also where a key goes from
// one way to the other while its hammer is at the strings. Method: three keys, the middle one without a
// stretch, struck all together, two of them, one alone, and one after the other.
TEST_CASE("loud key: asked ahead or after a closing", "[loop][loud_key]") {
  const Keys keys({{{33, 34}, 2, 0, true, each, true},
                   {{57, 58, 59}, 2, 0, true, one, false},
                   {{93, 94}, 0, 0, true, one, true}});
  struct Struck {
    int block, key;
  };
  const std::vector<Struck> blows{{2, 0}, {2, 1}, {2, 2}, {50, 0}, {50, 1}, {90, 2}, {120, 0}, {121, 2}};
  Loop loop(keys);
  loop.strings.ask(Asks::ahead);
  double held = 0.0, most = 0.0, worst = -1.0;
  int alone = 0, together = 0, third = 0, over = 0, caught = 0;
  std::array<bool, 3> was_ahead{};
  for (int k = 0; k < 200; ++k) {
    for (int key = 0; key < 3; ++key) loop.strings.set_damper(key, key == 1 && k > 100 ? 0.4 : 0.0);
    for (const Struck& blow : blows)
      if (blow.block == k) REQUIRE(loop.strings.strike(blow.key, 5 * blow.key, 6.0));
    loop.play(1);
    const bool several = loop.strings.struck(0) && loop.strings.struck(2);
    std::vector<int> want;
    for (int key = 0; key < 3; ++key) {
      if (!loop.strings.struck(key)) continue;
      const bool ahead = several && key != 1;
      std::array<int, bdsm::kLoopKeyRows> row{};
      const int rows = loop.strings.rows_of(key, row.data());
      if (!ahead) want.insert(want.end(), row.begin(), row.begin() + rows);
      over += ahead != was_ahead[at(key)] && key != 1;
      was_ahead[at(key)] = ahead;
    }
    REQUIRE(loop.strings.irregular() == static_cast<int>(want.size()));
    CHECK(std::equal(want.begin(), want.end(), loop.strings.irregular_rows()));
    together += several, alone += loop.strings.struck(0) != loop.strings.struck(2);
    third += loop.strings.struck(1);
    double given = loop.strings.brought();
    for (const int key : loop.strings.struck_keys())
      for (const LoopKey::Catch& back : loop.strings.hammer(key).catches()) given -= back.energy, ++caught;
    loop.finish();
    const double now = loop.energy();
    most = std::fmax(most, now);
    worst = std::fmax(worst, now - held - given);
    held = now;
  }
  std::printf(
      "[loud key] two stretched keys are asked ahead in %d blocks, one of them by itself after a closing in "
      "%d, going from one way to the other %d times; the third after a closing in %d; %d hammers caught; the "
      "most that comes from nowhere in a block is %.1e of all energy\n",
      together, alone, over, third, caught, worst / most);
  CHECK((together >= 10 && alone > 10 && over >= 5 && third > 10));
  CHECK(caught == static_cast<int>(blows.size()));
  CHECK(worst < 1e-12 * most);
}

// Claim: settle() says how far the speeds have to go down for the energy to become less by what is too much;
// and if they do not have that much, how they give most. Method: speeds and debts at random, some of them
// none; with all speeds k of what they are the strings hold square k^2 + mixed k more than at rest.
TEST_CASE("loud key: the ledger's law", "[loop][loud_key]") {
  std::mt19937_64 rng(61);
  std::normal_distribution<double> g;
  int paid_off = 0, owed = 0;
  for (int i = 0; i < 100000; ++i) {
    const double square = std::exp(3.0 * g(rng)), size = square * std::exp(g(rng));
    const LoudKey::Speeds of{.square = square, .mixed = size * g(rng)};
    const double over = size * (std::exp(2.0 * g(rng)) - 0.2);
    const LoudKey::Settled how = LoudKey::settle(over, of);
    const auto less = [&of](double keep) {  // E(1) - E(keep)
      return of.square * (1.0 - keep * keep) + of.mixed * (1.0 - keep);
    };
    const double small = 1e-13 * (of.square + std::fabs(of.mixed) + std::fabs(over));
    REQUIRE((how.keep >= 0.0 && how.keep <= 1.0));
    REQUIRE(std::fabs(how.took - less(how.keep)) < small);
    REQUIRE(std::fabs(how.took - LoudKey::lost(of, 1.0 - how.keep)) < small);
    if (over <= 0.0) {
      REQUIRE((how.keep == 1.0 && how.done));
    } else if (how.done) {
      REQUIRE(std::fabs(how.took - over) < small);
      ++paid_off;
    } else {
      REQUIRE(how.took < over + small);
      for (int j = 0; j <= 50; ++j) REQUIRE(less(0.02 * j) < how.took + small);
      ++owed;
    }
  }
  std::printf("[loud key] the ledger's law: %d debts paid, %d not to be paid at once\n", paid_off, owed);
  CHECK((paid_off > 20000 && owed > 20000));
}

// Claim: the top strings bear any playing: struck as fast as their hammers come back, harder than the piano's
// hammers fly, with nothing to damp them but the bridge, every number stays finite, and what they and the
// bridge hold is never more than the blows have brought. Struck as hard as the piano strikes, up to thirty
// times a second, hardly a block leaves them more than it found and the blows brought, and what a key owes
// then it has paid in the next. Method: three equal strings, or two such keys at once, which are asked ahead
// of the closing; blows 2 to 20 ms apart at 8 m/s, and 30 to 60 at 6.
TEST_CASE("loud key: quick hard blows at the top", "[loop][loud_key]") {
  const int count = GENERATE(1, 2);
  CAPTURE(count);
  for (const int note : {84, 96, 108})
    for (const bool wild : {false, true}) {
      CAPTURE(note, wild);
      std::vector<Keys::Key> of{{{note, note, note}, 0, 0, true, one, true}};
      if (count == 2) of.push_back({{note - 1, note - 1, note - 1}, 0, 0, true, one, true});
      const Keys keys(of);
      Loop loop(keys);
      loop.strings.ask(Asks::ahead);
      for (int key = 0; key < count; ++key) loop.strings.set_damper(key, 0.0);
      std::mt19937_64 rng(17);
      std::uniform_real_distribution<double> unit(0.0, 1.0);
      const int least = wild ? 3 : 45, more = wild ? 27 : 45;
      int next = 0, blows = 0, above = 0, row = 0, longest = 0;
      double held = 0.0, brought = 0.0, worst = 0.0, share = 0.0;
      for (int k = 0; k < 2000; ++k) {
        if (k == next) {
          for (int key = 0; key < count; ++key)
            blows += loop.strings.strike(key, static_cast<int>(kB * unit(rng)), wild ? 8.0 : 6.0);
          next = k + least + static_cast<int>(more * unit(rng));
        }
        loop.play(1);
        double given = 0.0;
        for (int key = 0; key < count; ++key) given += thrown_into(loop.strings, key);
        const double may = held + given;
        brought += given;
        loop.finish();
        held = loop.energy();
        REQUIRE(std::isfinite(held));
        const bool owes = held > (1.0 + 1e-12) * may;
        above += owes, row = owes ? row + 1 : 0, longest = std::max(longest, row);
        worst = std::fmax(worst, held / may - 1.0);
        share = std::fmax(share, held / brought);
      }
      std::printf(
          "[loud key] note %d, %d at once, %d blows of %.0f m/s: at the most %.2f of what they had brought; "
          "%d "
          "blocks above what they may, by %.1e at the most; the ledgers took %.1e of it all\n",
          note, count, blows, wild ? 8.0 : 6.0, share, above, worst, paid(loop.strings) / brought);
      CHECK(share < 1.0);
      if (!wild) CHECK((above <= 4 && longest <= 1 && worst < 0.01));
    }
}

// ===========================================================================================================
// Who is loud
// ===========================================================================================================

// Claim: a string is loud from four times its own limit on, at once if it is put into motion so, and stays so
// down to that limit and for one block more, in which it goes over to its mean; what counts is the largest of
// late, which fades by 3 % a block. Its limit is a quarter of the square of 1e-4 of its tension. And no
// string is loud whose level is less than kShare of the loudest's: it falls quiet, and is looked at again
// when that one has faded. Method: one string, its motion made so large that its level is what is asked for;
// and two of different keys.
TEST_CASE("loud key: who is loud", "[loop][loud_key]") {
  const Keys keys({{{40}, 0, 0, false, each, true}, {{45}, 2, 0, false, each, true}});
  const std::vector<Motion> start = struck(keys, 55);
  Loop loop(keys);
  const auto limit = [&](int k) {
    return 0.25 * std::pow(1e-4 * keys.sources[at(k)].string[0].tension_n, 2);
  };
  // The level of string s's motion, times so much. It goes with the fourth power of the motion as long as the
  // string is not displaced along itself.
  const auto level = [&](int s, double times) {
    std::vector<double> state = start[at(s)].state;
    for (double& x : state) x *= times;
    const std::vector<double> along(at(bdsm::pair_state_size(loop.strings.along(s)->partials())), 0.0);
    return loop.strings.stretch(s).string(0).level({.state = state.data(), .along = along.data()});
  };
  const auto put = [&](int s, double wanted) {
    const double times = std::pow(wanted / level(s, 1.0), 0.25);
    std::vector<double> state = start[at(s)].state;
    for (double& x : state) x *= times;
    loop.strings.set_state(s, state.data(), {}, {});
  };
  const auto block = [&] {
    loop.play();
    loop.finish();
  };

  // 1. By itself.
  put(0, 3.99 * limit(0));
  CHECK(loop.strings.census().loud == 0);
  put(0, 4.01 * limit(0));
  CHECK(loop.strings.census().loud == 1);
  CHECK(std::isinf(loop.strings.energy_at_most(0.0)));  // and nobody sends the piano to sleep
  double before = loop.strings.stretch(0).level(0);
  int loud = 0;
  for (; loud < 4000 && before >= limit(0); ++loud) {
    CHECK((loop.strings.census().loud == 1 && loop.strings.census().leaning == 0));
    block();
    const double now = loop.strings.stretch(0).level(0);
    CHECK(now >= 0.97 * before * (1.0 - 1e-15));
    before = now;
  }
  CHECK((loud > 40 && loud < 4000));  // 45 blocks by the fading alone
  CHECK(loop.strings.census().loud == 1);
  block();
  CHECK((loop.strings.census().loud == 0 && loop.strings.census().leaning == 1));
  const LoudKey& key = loop.strings.stretch(0);
  CHECK((key.level(0) == 0.0 && key.leans(0) > LoudKey::kStill * keys.sources[0].string[0].tension_n));
  CHECK(key.energy() == key.string(0).energy_of(key.leans(0), loop.strings.along(0)->place(0)));

  // 2. Beside a louder one, whose damper falls after a while.
  loop.strings.clear();
  loop.board.clear();
  loop.run_all(DenseBoard::kFar);
  loop.strings.set_damper(1, 0.0);
  put(1, 1e5 * limit(1));
  block();
  put(0, 0.9 * LoudKey::kShare * loop.strings.stretch(1).level(0));
  CHECK(loop.strings.stretch(0).level(0) == 0.0);  // it would be loud by its own limit
  CHECK(0.9 * LoudKey::kShare * loop.strings.stretch(1).level(0) > 20.0 * limit(0));
  loop.strings.set_damper(1, 1.0);
  int quiet = 0;
  while (quiet < 2000 && loop.strings.stretch(0).level(0) == 0.0) block(), ++quiet;
  std::printf(
      "[loud key] at four times its limit a string is loud for %d blocks; beside a louder one, which is "
      "damped, it waits for %d\n",
      loud, quiet);
  CHECK((quiet > 20 && quiet < 2000));
  CHECK(loop.strings.stretch(0).level(0) >=
        LoudKey::kLouder * LoudKey::kShare * 0.97 * loop.strings.stretch(1).level(0));
}

// Claim: the passes of all calm strings together take no more than kMostWork, but for a block or two after
// one of them has come back. Of more strings than that has room for the loudest have passes, and as many as
// fit in; the others lean, and nobody gets energy by going from one side to the other. When there is room
// again they come back. Method: sixteen low strings, each a key by itself, as loud as one another but for
// 10 dB; 400 blocks; then dampers fall on the loud ones.
TEST_CASE("loud key: no room for all", "[loop][loud_key]") {
  std::vector<Keys::Key> of;
  for (int note = 22; note < 38; ++note) of.push_back({{note}, 2, 0, false, each, true});
  const Keys keys(of);
  std::vector<Motion> start = struck(keys, 60);
  Loop loop(keys, true, 100.0);
  for (int k = 0; k < loop.strings.keys(); ++k) loop.strings.set_damper(k, 0.0);
  loop.start(start);
  const double loudest = loop.strings.stretch(0).level(0);
  const auto level = [&](int k) { return loop.strings.stretch(k).level(0); };
  for (int k = 0; k < loop.strings.keys(); ++k) {
    // The level goes with the fourth power of the motion, as long as nothing has moved along itself. Neither
    // the first strings nor the last are the loudest.
    const double want = loudest * std::pow(10.0, -((7 * k) % 16) / 15.0);
    for (double& x : start[at(k)].state) x *= std::pow(want / level(k), 0.25);
  }
  loop.strings.clear();
  loop.board.clear();
  loop.run_all(DenseBoard::kFar);
  loop.start(start);
  const auto work = [&](bool all) {
    double sum = 0.0;
    for (int k = 0; k < loop.strings.keys(); ++k)
      if (all || level(k) > 0.0) sum += loop.strings.stretch(k).string(0).work();
    return sum;
  };
  REQUIRE(work(false) > 1.5 * LoopStrings::kMostWork);
  REQUIRE(loop.strings.census().loud == loop.strings.strings());
  double held = 0.0, most = 0.0, least = 1.0, rises = -1.0;
  int above = 0;
  bool sorted = true;
  for (int b = 0; b < 400; ++b) {
    loop.play();
    loop.finish();
    const double now = loop.energy();
    if (b > 0) rises = std::fmax(rises, now / held - 1.0);
    held = now;
    if (b == 1)
      for (int j = 0; j < loop.strings.keys(); ++j)
        for (int k = 0; k < loop.strings.keys(); ++k)
          sorted = sorted && !(level(j) > 0.0 && level(k) == 0.0 && (7 * j) % 16 > (7 * k) % 16 + 2);
    if (b < 1) continue;
    const double share = work(false) / LoopStrings::kMostWork;
    most = std::fmax(most, share), least = std::fmin(least, share), above += share > 1.0;
  }
  CHECK(sorted);
  CHECK((most < 1.2 && above < 20));
  CHECK(least > 0.6);
  CHECK(rises < 1e-12);
  CHECK(loop.strings.census().loud + loop.strings.census().leaning == loop.strings.strings());

  // Whoever has had passes is damped now, and the others follow.
  std::vector<int> calm;
  for (int k = 0; k < loop.strings.keys(); ++k)
    level(k) > 0.0 ? loop.strings.set_damper(k, 1.0) : calm.push_back(k);
  int blocks = 0;
  const auto back = [&] {
    return std::all_of(calm.begin(), calm.end(), [&](int k) { return level(k) > 0.0; });
  };
  for (; blocks < 3000 && !back(); ++blocks) loop.play(), loop.finish();
  std::printf(
      "[loud key] %d low strings would take %.2f of the room for passes: they take %.2f at the least, %.2f "
      "at "
      "the most, and more than there is in %d of 400 blocks; the %d without come back %d blocks after the "
      "others are damped\n",
      loop.strings.strings(), work(true) / LoopStrings::kMostWork, least, most, above,
      static_cast<int>(calm.size()), blocks);
  CHECK((!calm.empty() && back()));
}

// Claim: strings that a louder one drowns go without passes, but swing as if they were stretched all the
// same, but for a part of what that does to them: a tenth where they share a rod and the stretch is even, a
// third where each has its own, whose uneven part the mean does not know. When a damper rests on them they
// let go of the bridge, and then they may sleep. Method: three strings of a key beside one that is 20 dB
// louder, a quarter of a second, on a board as stiff as a piano's; the reference with all of them stretched,
// and with the loud one alone.
TEST_CASE("loud key: what a quiet string keeps", "[loop][loud_key]") {
  constexpr double kHeavier = 100.0;
  const bool rods = GENERATE(false, true);
  CAPTURE(rods);
  const Keys keys(
      {{{28}, 0, 0, false, each, true},
       {rods ? std::vector{45, 46, 47} : std::vector{57, 58, 59}, 2, 0, false, rods ? each : one, true}});
  std::vector<Motion> start = struck(keys, 58);
  Loop loop(keys, true, kHeavier);
  loop.strings.set_damper(1, 0.0);
  loop.start(start);
  const double loudest = loop.strings.stretch(0).level(0);
  for (int i = 0; i < 3; ++i) {
    // The level goes with the fourth power of the motion, as long as nothing has moved along itself.
    const double times = std::pow(1e-2 * loudest / loop.strings.stretch(1).level(i), 0.25);
    REQUIRE(std::isfinite(times));
    for (double& x : start[at(1 + i)].state) x *= times;
  }
  loop.strings.clear();
  loop.board.clear();
  loop.run_all(DenseBoard::kFar);
  loop.start(start);
  for (int k = 0; k < 10; ++k) loop.play(), loop.finish();
  Stepped all(keys, start, kHeavier), calm(keys, start, kHeavier);
  calm.stretched.erase(calm.stretched.begin() + 1, calm.stretched.end());
  for (Stepped* x : {&all, &calm}) go_on_from(*x, loop), x->share[1] = 0.0;
  int passes = 0;
  double leant = 0.0;
  for (int k = 0; k < 375; ++k) {
    passes += loop.strings.census().loud - 1;
    for (int i = 0; i < 3; ++i) leant = std::fmax(leant, loop.strings.stretch(1).leans(i));
    loop.play();
    loop.finish();
    for (int m = 0; m < kB; ++m) all.sample(), calm.sample();
  }
  const double off = all_apart(loop.strings, all, 1), none = all_apart(loop.strings, calm, 1);
  std::printf(
      "[loud key] quiet strings%s that lean with %.3f N at the most: after 375 blocks their motions are off "
      "by "
      "%.1e, from strings without a stretch by %.1e; %d passes of theirs\n",
      rods ? ", rods of their own" : "", leant, off, none, passes);
  CHECK(passes == 0);
  CHECK(loop.strings.census().leaning == 3);
  CHECK(none > 0.5);
  CHECK(off < (rods ? 0.3 : 0.1) * none);

  loop.strings.set_damper(1, 1.0);
  int leaning = 0;
  while (leaning < 1000 && loop.strings.census().leaning > 0) loop.play(), loop.finish(), ++leaning;
  CHECK((leaning > 3 && leaning < 60));
}

// Claim: a string that falls quiet has only the mean of its stretch any more, and if that holds more than the
// stretch did, its speeds pay for it. Method: a loud string is drowned by one that is suddenly much louder,
// after 1 to 60 blocks, so at any moment of its swing; the books of its key in the two blocks that it takes.
TEST_CASE("loud key: drowned", "[loop][loud_key]") {
  const Keys keys({{{33}, 0, 0, false, each, true}, {{45}, 0, 0, false, each, true}});
  std::vector<Motion> start = struck(keys, 57);
  const Motion louder = start[1];
  for (double& x : start[1].state) x = 0.0;
  Loop loop(keys);
  double worst = -1.0;
  int owed = 0, leaning = 0;
  for (int blocks = 1; blocks <= 60; ++blocks) {
    loop.strings.clear();
    loop.board.clear();
    loop.run_all(DenseBoard::kFar);
    loop.start(start);
    for (int k = 0; k < blocks; ++k) loop.play(), loop.finish();
    REQUIRE(loop.strings.stretch(0).level(0) > 0.0);
    std::vector<double> state = louder.state;
    for (double& x : state) x *= 20.0;
    const LoopString& other = loop.strings.string(1);
    loop.strings.set_state(1, state.data(), {other.place(0), other.place(1)},
                           {other.speed(0), other.speed(1)});
    double held = held_by(loop.strings, keys, 0);
    for (int k = 0; k < 2; ++k) {
      std::vector<double> speeds;
      for (int r = 0; r < loop.strings.rows().count(); ++r) speeds.push_back(loop.host.bank.flow_now(r));
      loop.play();
      const double may = held + work_on(loop, keys, 0, speeds);
      loop.finish();
      held = held_by(loop.strings, keys, 0);
      worst = std::fmax(worst, held / may - 1.0);
    }
    owed += loop.strings.stretch(0).level(0) > 0.0;
    leaning += loop.strings.stretch(0).leans(0) > 0.0;
  }
  std::printf("[loud key] drowned at 60 moments: at most %.1e above what it had; %d times it owed\n", worst,
              owed);
  CHECK(worst < 1e-12);
  CHECK((owed < 6 && leaning + owed == 60));
}

// Claim: a key whose strings could be loud but hardly swing (LoudKey::kStill) plays bit for bit as one whose
// strings cannot be stretched. Method: the same soft playing, hammers and all but the stretch's own, on both;
// under a hammer a string always has a pass, so here nothing is struck, and the strings begin in motion.
TEST_CASE("loud key: quiet strings play as if they had no stretch", "[loop][loud_key]") {
  std::vector<Motion> start = struck(small_piano(), 56);
  for (Motion& m : start)
    for (double& x : m.state) x *= 1e-3;
  Loop with(small_piano(true)), without(small_piano(false));
  int differ = 0;
  for (Loop* x : {&with, &without}) x->start(start);
  for (int k = 0; k < 100; ++k) {
    for (Loop* x : {&with, &without}) x->play();
    CHECK((with.strings.census().loud == 0 && with.strings.census().leaning == 0));
    differ += !std::equal(with.board.moves(), with.board.moves() + with.strings.rows().numbers(),
                          without.board.moves());
    for (Loop* x : {&with, &without}) {
      tell(x->strings, k);
      x->finish();
    }
  }
  CHECK(differ == 0);
  CHECK_FALSE(with.energy() != without.energy());
}

// ===========================================================================================================
// The lists, clear, refusals, memory
// ===========================================================================================================

// Claim: the order of the units leaves every bit as it is, and who is loud does not depend on it either.
// Method: the books' playing twice, once with the units of every list of the strings shuffled.
TEST_CASE("loud key: whoever runs the units", "[loop][loud_key]") {
  const Asks who = GENERATE(Asks::all, Asks::ahead);
  CAPTURE(who);
  Loop a(small_piano()), b(small_piano());
  for (Loop* x : {&a, &b}) x->strings.ask(who);
  b.shuffled = true;
  int differ = 0, loud = 0, leaning = 0;
  for (int k = 0; k < 150; ++k) {
    for (Loop* x : {&a, &b}) {
      tell(x->strings, k - 1);
      strike(x->strings, k);
      x->play(2);
    }
    const std::size_t numbers = a.strings.rows().numbers();
    differ += !std::equal(a.board.moves(), a.board.moves() + numbers, b.board.moves());
    for (Loop* x : {&a, &b}) x->finish();
    differ += !std::equal(a.strings.pulls(), a.strings.pulls() + numbers, b.strings.pulls());
    const LoopStrings::Census one = a.strings.census(), other = b.strings.census();
    differ += one.loud != other.loud || one.leaning != other.leaning;
    loud += one.loud, leaning += one.leaning;
  }
  CHECK(differ == 0);
  CHECK((loud > 300 && leaning > 100));
  CHECK_FALSE(a.energy() != b.energy());
}

// Claim: after clear() a piano with loud strings plays as new, bit for bit. Method: a playing on new strings;
// then some blocks more, a clear() with a hammer near and strings loud, and the same playing.
TEST_CASE("loud key: clear", "[loop][loud_key]") {
  const Keys& keys = small_piano();
  const auto playing = [&](Loop& loop, int blocks) {
    std::vector<double> all;
    for (int k = 0; k < blocks; ++k) {
      tell(loop.strings, k - 1);
      strike(loop.strings, k);
      loop.play(1);
      all.insert(all.end(), loop.board.forces(), loop.board.forces() + loop.strings.rows().numbers());
      loop.finish();
    }
    return all;
  };
  Loop loop(keys);
  const std::vector<double> first = playing(loop, 50);
  CHECK((loop.strings.census().loud > 3 && loop.strings.census().struck > 0));
  loop.strings.clear();
  CHECK((loop.strings.census().loud == 0 && paid(loop.strings) == 0.0));
  loop.board.clear();
  loop.run_all(DenseBoard::kFar);
  CHECK(loop.energy() == 0.0);
  CHECK(playing(loop, 50) == first);
}

// Claim: init() and build() refuse what loud_key.hpp and loop_strings.hpp say they do, and the audio path
// does not allocate. Method: the good keys, each time with one thing made wrong; and the books' playing,
// watched.
TEST_CASE("loud key: refusals, memory, and nothing allocates", "[loop][loud_key][rt]") {
  const Keys& keys = small_piano();
  const std::vector<LoopKeySource>& good = keys.sources;
  std::vector<bdsm::la::Dd> scratch(LoopStrings::scratch(good));

  // 1. A key by itself.
  const LoopKeySource &two = good[1], &three = good[2];
  CHECK((LoudKey::wanted(two) && !LoudKey::wanted(small_piano(false).sources[1])));
  CHECK((LoudKey::rods_of(two) == 2 && LoudKey::rods_of(three) == 1));
  CHECK(LoudKey::required_bytes(small_piano(false).sources[1]) == 0);
  const std::size_t bytes = LoudKey::required_bytes(two);
  REQUIRE(bytes > 0);
  bdsm::HeapArena arena(bytes), small(bytes - 1);
  LoudKey key;
  CHECK(key.init(small, two) == Status::out_of_memory);
  CHECK(key.strings() == 0);
  REQUIRE(key.init(arena, two) == Status::ok);
  CHECK((arena.used() == bytes && key.strings() == 2 && key.rows() == 6 && key.own_rods()));

  // 2. Keys that are none.
  LoopStrings s;
  bdsm::HeapArena room(LoopStrings::required_bytes(good, kLoopAxes));
  const auto refused = [&](auto&& change) {
    std::vector<LoopKeySource> bad = good;
    change(bad);
    CHECK(LoopStrings::required_bytes(bad, kLoopAxes) == 0);
    CHECK(s.init(room, bad, kLoopAxes) == Status::invalid_argument);
    CHECK((room.used() == 0 && s.strings() == 0));
  };
  refused([](auto& k) { k[2].string[1].stretch_n = 0.0; });  // only some of its strings
  refused([](auto& k) { k[2].string[0].stretch_n = 0.0; });
  refused([](auto& k) { k[2].string[0].stretch_n = -1e5; });
  refused([](auto& k) { k[2].string[0].stretch_n = std::nan(""); });
  refused([](auto& k) { k[2].string[1].along = nullptr; });               // no rod at all
  refused([](auto& k) { k[2].string[0].along = k[2].string[1].along; });  // two rods for three strings
  CHECK(LoopStrings::required_bytes(good, kD) == 0);  // a board without the third direction
  REQUIRE(s.init(room, good, kLoopAxes) == Status::ok);
  const auto not_built = [&](auto&& change) {
    std::vector<LoopKeySource> bad = good;
    change(bad);
    CHECK(s.build(bad, kT, scratch) == Status::invalid_argument);
  };
  const double none = std::numeric_limits<double>::quiet_NaN();
  not_built([&](auto& k) { k[1].string[1].tension_n = 0.0; });
  not_built([&](auto& k) { k[1].string[0].tension_n = none; });
  not_built([&](auto& k) { k[1].string[0].length_m = 0.0; });
  not_built([&](auto& k) { k[1].string[0].stretch_n = std::numeric_limits<double>::infinity(); });
  not_built([&](auto& k) { k[1] = small_piano(false).sources[1]; });
  REQUIRE(s.build(good, kT, scratch) == Status::ok);

  // 3. The audio path, watched. The board is the test's own and is not on it.
  const Asks who = GENERATE(Asks::all, Asks::ahead);
  CAPTURE(who);
  Loop loop(keys);
  loop.strings.ask(who);
  int loud = 0;
  for (int k = 0; k < 100; ++k) {
    tell(loop.strings, k - 1);
    bdsmtest::rt::g_allocs = 0;
    bdsmtest::rt::g_watch = true;
    strike(loop.strings, k);
    loop.strings.use_loop(loop.strings.choose_loop());
    loop.strings.give_free_moves(loop.board.free_moves(), loop.board.steady(), loop.board.swinging());
    for (const LoopPhase phase :
         {LoopPhase::pulls, LoopPhase::deviation, LoopPhase::deviation, LoopPhase::finish}) {
      loop.strings.give_moves(loop.board.moves());
      loop.strings.give_forces(loop.board.forces());
      const int units = loop.strings.begin(phase);
      for (int u = 0; u < units; ++u) loop.strings.run_unit(phase, u);
    }
    bdsmtest::rt::g_watch = false;
    REQUIRE(bdsmtest::rt::g_allocs.load() == 0);
    loud += loop.strings.census().loud;
  }
  CHECK(loud > 200);
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  loop.strings.clear();
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
}

}  // namespace
