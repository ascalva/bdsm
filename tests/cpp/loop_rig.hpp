#pragma once
// -- Tests / loop rig: a small piano, once in blocks of the closed loop and once sample by sample -----------
// OBJECT:    what the tests of the full soundboard's strings share: some keys of the piano with their
//            strings, dampers and hammers (Keys); a bank of modes as a board, whose every mode moves
//            every row (Bank); the same strings, hammers and board solved together in every sample, as a
//            reference (Stepped); and a block of the closed loop in the contract's order on one thread
//            (Loop).
// INVARIANT: the reference knows nothing of blocks of 32, of loops, answers or lists. A key without a
//            hammer it steps with PairBody's walk, the string's small steps one after the other
//            (test_pair_string.cpp holds its books against the engine's string). A key with a hammer it
//            steps with BlockKey<8>, sample by sample (test_block_key.cpp holds it against the engine's
//            cluster and against 32 digits). The board is the engine's own bank.
//            A string along itself it steps with PairBody's walk as well, with one row for the two directions
//            of that body.
// ENFORCED:  by construction.
// SEE:       its users, test_loop_strings.cpp and test_loop_key.cpp; dense_board.hpp (the board in
//            blocks); block_rig.hpp (single strings); junctions/loop_contract.hpp (a block's order).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <numeric>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/board_frame.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/block_key.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/loop_key.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/la/dense.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/resonators/string_along.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_rig.hpp"
#include "dense_board.hpp"

namespace looprig {

using bdsm::kLoopBlock;
using bdsm::kPairDirections;
using bdsm::LoopDampers;
using bdsm::LoopKey;
using bdsm::LoopKeySource;
using bdsm::LoopPhase;
using bdsm::LoopRows;
using bdsm::LoopString;
using bdsm::LoopStrings;
using bdsm::PairBody;
using bdsm::Status;
using bdsmtest::DenseBoard;
using blockrig::KeyString;
using blockrig::kFs;
using Asks = LoopStrings::Asks;
using Lift = LoopStrings::Lift;

inline constexpr int kB = kLoopBlock;
inline constexpr int kD = kPairDirections;
inline constexpr double kT = 1.0 / kFs;

constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }
constexpr std::size_t at(int row, int m) { return static_cast<std::size_t>(row * kB + m); }

// ===========================================================================================================
// The small piano
// ===========================================================================================================

/// The engine's strings of some keys with their hammers, and what LoopStrings is built from.
struct Keys {
  /// A key: the notes that its strings are taken from (so that no two of them are alike), the points of
  /// its damper (0: none), its small steps (0: as the table has them for its first note), whether it has a
  /// hammer, that of its first note, and which of its strings hold the bridge along themselves: none, each,
  /// or all as one on the row of the middle one.
  enum class Along { none, each, one };
  struct Key {
    std::vector<int> notes;
    int points = 2, steps = 0;
    bool hammer = false;
    Along along = Along::none;
  };
  explicit Keys(const std::vector<Key>& of) {
    for (const Key& key : of) {
      LoopKeySource source;
      source.unisons = static_cast<int>(key.notes.size());
      source.steps = key.steps > 0 ? key.steps : blockrig::steps_of(key.notes[0]);
      for (std::size_t i = 0; i < key.notes.size(); ++i) {
        made.push_back(std::make_unique<KeyString>(key.notes[i], key.points, source.steps));
        const KeyString& s = *made.back();
        source.string[i] = {.direction = {&s.string, &s.string}, .damper = s.full};
        const bool middle = i == key.notes.size() / 2;
        rods.push_back(nullptr);
        if (key.along == Along::none || (key.along == Along::one && !middle)) continue;
        axes = bdsm::kLoopAxes;
        rods.back() = std::make_unique<Rod>(key.notes[i], key.along == Along::one ? source.unisons : 1);
        source.string[i].along = &rods.back()->string;
      }
      if (key.hammer) source.hammer = hammer_of(key.notes[0], source.steps);
      sources.push_back(source);
    }
  }
  /// The first string of a note along itself, or so many like it as one.
  struct Rod {
    Rod(int note, int strings) {
      const bdsm::StringKeySpec& key = blockrig::keys().keys[note - bdsm::PianoSpec::kLowestNote].key;
      const bdsm::StringAlong s = bdsm::string_along(bdsm::StringKey<double>::tuned(key, 0), strings);
      const int modes = bdsm::along_modes(s, kTopHz);
      arena = std::make_unique<bdsm::HeapArena>(bdsm::CBString<double>::required_bytes(modes, 0));
      REQUIRE(string.init(*arena, modes, 0, kFs) == Status::ok);
      REQUIRE(bdsm::configure_string_along(string, s, kTopHz) == Status::ok);
    }
    static constexpr double kTopHz = 9000.0;
    std::unique_ptr<bdsm::HeapArena> arena;
    bdsm::CBString<double> string;
  };
  /// The hammer of a note, at the strings' port 0 (KeyString), and its softer side.
  static bdsm::LoopHammerSource hammer_of(int note, int steps) {
    const bdsm::HammerSpec& spec = blockrig::keys().keys[note - bdsm::PianoSpec::kLowestNote].key.hammer;
    bdsm::HammerSpec soft = spec;
    soft.felt_force_1mm_n *= 0.4;
    const bdsm::HammerPush push = bdsm::hammer_push(spec.horizontal_fraction);
    bdsm::LoopHammerSource hammer{.port = 0,
                                  .y0 = kT / steps / spec.mass_kg,
                                  .felt = spec.felt_law(),
                                  .soft = soft.felt_law(),
                                  .catch_m = spec.catch_distance_m};
    // The strings do not lie in one plane: the hammer reaches the second a little later, the third
    // earlier.
    hammer.gap_m = {-spec.catch_distance_m, -spec.catch_distance_m - 2e-5, -spec.catch_distance_m + 1e-5};
    hammer.share.fill({-push.vertical, -push.horizontal});
    return hammer;
  }
  [[nodiscard]] int strings() const { return static_cast<int>(made.size()); }
  std::vector<std::unique_ptr<KeyString>> made;
  std::vector<std::unique_ptr<Rod>> rods;  ///< [string]: nullptr for one that has none
  std::vector<LoopKeySource> sources;
  int axes = kD;  ///< the directions of the board that it needs
};

/// A bank of modes with a port for each row, its shapes drawn. Light modes, so that strings and board
/// feel each other well.
struct Bank {
  explicit Bank(int rows) : arena(bdsm::ModalBank<double>::required_bytes(kModes, rows)) {
    std::mt19937_64 rng(21);
    std::uniform_real_distribution<double> draw(-1.0, 1.0);
    REQUIRE(bank.init(arena, kModes, rows, kFs) == Status::ok);
    for (int n = 0; n < kModes; ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(60.0 * std::pow(1.45, n), 15.0 + 40.0 * n, 0.1, kFs, c) ==
              Status::ok);
      bank.set_mode(n, c);
      for (int r = 0; r < rows; ++r) bank.set_weight(r, n, draw(rng));
    }
    bank.prepare();
    REQUIRE(bank.set_sleep(0.0) == Status::ok);
  }
  static constexpr int kModes = 16;
  bdsm::HeapArena arena;
  bdsm::ModalBank<double> bank;
};

/// How a string moves: by its free partials, and its ends.
struct Motion {
  std::vector<double> state;
  std::array<double, 2> place{}, speed{};
};
/// Motions such as hammers leave, one for each string.
std::vector<Motion> struck(const Keys& keys, unsigned seed) {
  std::mt19937_64 rng(seed);
  std::vector<Motion> all;
  for (const auto& key : keys.made) {
    Motion m;
    m.state.assign(at(bdsm::pair_state_size(key->string.bank().modes())), 0.0);
    for (int t = 0; t < kD; ++t) {
      std::vector<double> q, v;
      blockrig::strike(rng, key->string, q, v);
      for (std::size_t n = 0; n < q.size(); ++n) {
        m.state[at(bdsm::pair_place(static_cast<int>(n)) + t)] = (t == 0 ? 1.0 : 0.3) * q[n];
        m.state[at(bdsm::pair_speed(static_cast<int>(n)) + t)] = (t == 0 ? 1.0 : 0.3) * v[n];
      }
    }
    all.push_back(m);
  }
  return all;
}

// ===========================================================================================================
// The reference: strings, hammers and board solved together in every sample
// ===========================================================================================================

/// A key with a hammer, sample by sample: the engine's struck key in blocks of 8, in which all strings of
/// the key are all the time.
struct SteppedKey {
  static constexpr int kEight = 8;  ///< samples in one of its blocks
  using Key = bdsm::BlockKey<kEight>;
  /// `first`: its first string.
  SteppedKey(const LoopKeySource& from, int first_string) : source(from), first(first_string) {
    Key::Size size;
    size.felts = from.unisons, size.steps = from.steps;
    size.points = from.string[0].direction[0]->dashpot_points();
    std::vector<Key::Unison<double>> strings(at(from.unisons));
    for (int i = 0; i < from.unisons; ++i) {
      for (int t = 0; t < kD; ++t)
        size.partials[at(kD * i + t)] = from.string[at(i)].direction[at(t)]->bank().modes();
      strings[at(i)].string = from.string[at(i)].direction;
      strings[at(i)].row = {kD * i, kD * i + 1};
      strings[at(i)].share = from.hammer.share[at(i)];
    }
    arena = std::make_unique<bdsm::HeapArena>(Key::required_bytes(size));
    REQUIRE(key.init(*arena, size) == Status::ok);
    REQUIRE(key.build(std::span<const Key::Unison<double>>(strings), from.hammer.port, from.hammer.felt,
                      from.hammer.y0, kT) == Status::ok);
    for (int q = 0; q < key.rows(); ++q) key.follow(q, moves[at(q)].data());
  }
  /// The strength of the damper, as a share of the full one.
  void press(double share) {
    for (int q = 0; q < key.rows(); ++q)
      REQUIRE(key.set_strength(q / kD, q % kD, share * source.string[at(q / kD)].damper) == Status::ok);
  }
  LoopKeySource source;
  int first;
  std::unique_ptr<bdsm::HeapArena> arena;
  Key key;
  std::array<std::array<double, kEight>, Key::kMaxStrings> moves{};
  std::vector<LoopKey::Throw> blows;  ///< of the next sample
};

/// In a sample a string pulls R + Z d on its row, d the change of the row's speed: R what it would pull
/// if the row kept its speed, and Z the same whatever hammer and felt do. The bank says d = d0 + Y0 e. So
/// (1 + Y0 Z) d = d0 - Y0 R, for all rows at once.
struct Stepped {
  Stepped(const Keys& keys, const std::vector<Motion>& start)
      : rows{keys.strings(), keys.axes}, n(rows.count()), host(n), lu(at(n * n)), pivot(at(n)) {
    std::size_t bytes = 0;
    for (const auto& key : keys.made) bytes += kD * PairBody::required_bytes(key->string.bank().modes());
    for (const auto& rod : keys.rods)
      bytes += rod != nullptr ? PairBody::required_bytes(rod->string.bank().modes()) : 0;
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    for (auto* x : {&place, &speed, &d, &e, &pull}) x->assign(at(n), 0.0);
    for (const LoopKeySource& source : keys.sources) {
      const int first = static_cast<int>(key_of.size());
      key_of.insert(key_of.end(), at(source.unisons), static_cast<int>(share.size()));
      share.push_back(source.string[0].damper > 0.0 ? 1.0 : 0.0);
      struck.push_back(source.hammer.port >= 0 ? std::make_unique<SteppedKey>(source, first) : nullptr);
    }
    for (int r = 0; r < n; ++r) {
      const int s = r % rows.strings, t = r / rows.strings;
      const KeyString& key = *keys.made[at(s)];
      const Motion& from = start[at(s)];
      bodies.push_back(nullptr);
      if (t == kD) {  // along itself: at rest, and on the first of its body's two directions
        full.push_back(0.0);
        if (keys.rods[at(s)] == nullptr) continue;
        const bdsm::CBString<double>& rod = keys.rods[at(s)]->string;
        bodies.back() = std::make_unique<PairBody>();
        REQUIRE(bodies.back()->init(*arena, rod.bank().modes()) == Status::ok);
        REQUIRE(bodies.back()->build(rod, rod, 1, kT) == Status::ok);
        const std::vector<double> still(at(bdsm::pair_state_size(rod.bank().modes())), 0.0);
        bodies.back()->begin_walk(still.data(), 0);
        continue;
      }
      bodies.back() = std::make_unique<PairBody>();
      PairBody& body = *bodies.back();
      REQUIRE(body.init(*arena, key.string.bank().modes()) == Status::ok);
      REQUIRE(body.build(key.string, key.string, key.steps, kT) == Status::ok);
      body.begin_walk(from.state.data(), t);
      place[at(r)] = from.place[at(t)];
      speed[at(r)] = from.speed[at(t)];
      full.push_back(key.full);
      if (SteppedKey* const its = struck[at(key_of[at(s)])].get())
        for (int k = 0; k < body.partials(); ++k)
          its->key.string(s - its->first, t)
              .set_state(k, from.state[at(bdsm::pair_place(k) + t)], from.state[at(bdsm::pair_speed(k) + t)]);
    }
    for (int i = 0; i < n; ++i)
      for (int j = 0; j < n; ++j)
        lu[at(i * n + j)] = (i == j ? 1.0 : 0.0) + host.bank.Y0(i, j) * first_answer(j);
    REQUIRE(bdsm::la::lu_factor(lu.data(), n, pivot.data()));
  }
  /// A hammer is thrown before the next sample; the damper lifts, and stays up until share says
  /// otherwise.
  void strike(int key, double speed_mps, bool una_corda) {
    struck[at(key)]->blows.push_back({.speed = speed_mps, .una_corda = una_corda});
  }
  /// Row q of a key with a hammer.
  [[nodiscard]] int row(const SteppedKey& key, int q) const { return rows.row(key.first + q / kD, q % kD); }
  /// One sample.
  void sample() {
    const int eighth = count % SteppedKey::kEight;
    // 1. What each would pull if its row kept its speed. A string that no hammer can reach: a trial,
    //    after which it is put back. A key with a hammer: its small steps, and the end's spring on top.
    for (int r = 0; r < n; ++r) {
      if (by_its_key(r) || bodies[at(r)] == nullptr) continue;
      PairBody& body = *bodies[at(r)];
      const int t = lane(r);
      const std::vector<double> before = state(r);
      double u = place[at(r)], v = speed[at(r)];
      pull[at(r)] = body.walk(0.0, strength(r), u, v).reaction;
      body.begin_walk(before.data(), t);
    }
    for (std::size_t k = 0; k < struck.size(); ++k) {
      if (struck[k] == nullptr) continue;
      SteppedKey& its = *struck[k];
      if (eighth == 0) {
        std::array<double, SteppedKey::Key::kMaxStrings> places{}, speeds{};
        for (int q = 0; q < its.key.rows(); ++q)
          places[at(q)] = place[at(row(its, q))], speeds[at(q)] = speed[at(row(its, q))];
        its.press(share[k]);
        count == 0 ? its.key.enter(places.data(), speeds.data(), its.source.hammer.gap_m.data())
                   : its.key.open(speeds.data());
      }
      for (const LoopKey::Throw& blow : its.blows) {
        const double before = its.key.stored();
        its.press(share[k] = 0.0);
        its.key.strike(blow.speed, blow.una_corda && its.source.unisons > 1 ? 1 : 0);
        REQUIRE(its.key.set_felt(blow.una_corda ? its.source.hammer.soft : its.source.hammer.felt));
        brought += its.key.stored() - before;
      }
      its.blows.clear();
      its.key.before(eighth);
      for (int q = 0; q < its.key.rows(); ++q) {
        const int r = row(its, q);
        pull[at(r)] = its.key.string(q / kD, q % kD).row_push(eighth) +
                      bodies[at(r)]->spring() * (place[at(r)] + 0.5 * kT * speed[at(r)]);
      }
    }
    // 2. The rows' moves and the forces that go with them.
    host.bank.free_pass(nullptr);
    for (int i = 0; i < n; ++i) {
      d[at(i)] = host.bank.flow_free(i) - host.bank.flow_now(i);
      for (int j = 0; j < n; ++j) d[at(i)] -= host.bank.Y0(i, j) * pull[at(j)];
    }
    bdsm::la::lu_solve(lu.data(), pivot.data(), n, d.data());
    for (int i = 0; i < n; ++i) e[at(i)] = -(pull[at(i)] + first_answer(i) * d[at(i)]);
    // 3. Both sides go through the sample.
    host.bank.apply(e.data());
    for (int r = 0; r < n; ++r) {
      d[at(r)] = host.bank.flow_end(r) - host.bank.flow_now(r);
      if (!by_its_key(r) && bodies[at(r)] != nullptr) {
        (void)bodies[at(r)]->walk(d[at(r)], strength(r), place[at(r)], speed[at(r)]);
        continue;
      }
      place[at(r)] += kT * (speed[at(r)] + 0.5 * d[at(r)]);
      speed[at(r)] += d[at(r)];
    }
    for (std::size_t k = 0; k < struck.size(); ++k) {
      if (struck[k] == nullptr) continue;
      SteppedKey& its = *struck[k];
      for (int q = 0; q < its.key.rows(); ++q) its.moves[at(q)][at(eighth)] = d[at(row(its, q))];
      its.key.after(eighth);
      if (its.key.clear(its.source.hammer.catch_m))
        caught.push_back({static_cast<int>(k), count, its.key.stop()});
      if (eighth == SteppedKey::kEight - 1) its.key.close();
    }
    ++count;
  }
  /// Row r's string is stepped by its key, which has a hammer. Along itself no string is.
  [[nodiscard]] bool by_its_key(int r) const {
    return r / rows.strings < kD && struck[at(key_of[at(r % rows.strings)])] != nullptr;
  }
  /// Which direction of its body moves with row r.
  [[nodiscard]] int lane(int r) const { return r / rows.strings < kD ? r / rows.strings : 0; }
  /// Z of row r; 0 where nothing hangs on it.
  [[nodiscard]] double first_answer(int r) const {
    return bodies[at(r)] != nullptr ? bodies[at(r)]->first_answer() : 0.0;
  }
  /// How hard the damper presses on row r's string now [kg/s].
  [[nodiscard]] double strength(int r) const { return share[at(key_of[at(r % rows.strings)])] * full[at(r)]; }
  /// Row r's string in the layout of a pair, its own direction's numbers. With a hammer: at the end of an
  /// eighth sample.
  [[nodiscard]] std::vector<double> state(int r) const {
    const int s = r % rows.strings, t = lane(r);
    const PairBody& body = *bodies[at(r)];
    const SteppedKey* const its = by_its_key(r) ? struck[at(key_of[at(s)])].get() : nullptr;
    std::vector<double> x(at(bdsm::pair_state_size(body.partials())), 0.0);
    for (int k = 0; k < body.partials(); ++k) {
      x[at(bdsm::pair_place(k) + t)] =
          its != nullptr ? its->key.string(s - its->first, t).position(k) : body.walk_position(k);
      x[at(bdsm::pair_speed(k) + t)] =
          its != nullptr ? its->key.string(s - its->first, t).velocity(k) : body.walk_velocity(k);
    }
    return x;
  }
  /// What strings, hammers, felts and board hold [J].
  [[nodiscard]] double energy() const {
    double all = host.bank.energy();
    for (int r = 0; r < n; ++r)
      if (bodies[at(r)] != nullptr)
        all += bodies[at(r)]->energy(state(r).data(), lane(r), place[at(r)], speed[at(r)]);
    for (const auto& its : struck) all += its != nullptr ? its->key.stored() : 0.0;
    return all;
  }
  /// A hammer that was caught.
  struct Caught {
    int key = 0, sample = 0;  ///< whose, and after which sample since the beginning
    double energy = 0.0;      ///< with this energy [J]
  };
  LoopRows rows;
  int n;
  Bank host;
  std::unique_ptr<bdsm::HeapArena> arena;
  std::vector<int> key_of;    ///< [string]
  std::vector<double> share;  ///< [key]: how hard its damper presses from now on, 0 to 1
  std::vector<std::unique_ptr<SteppedKey>> struck;  ///< [key]: nullptr for one without a hammer
  std::vector<std::unique_ptr<PairBody>> bodies;    ///< [row]: it walks in the row's direction; or nullptr
  std::vector<double> full;                         ///< [row]: its damper's full strength
  std::vector<double> place, speed;                 ///< [row]
  std::vector<double> lu;
  std::vector<int> pivot;
  std::vector<double> d, e, pull;  ///< [row]: of the last sample
  std::vector<Caught> caught;      ///< all so far
  double brought = 0.0;            ///< by all throws [J]
  int count = 0;                   ///< samples so far
};

// ===========================================================================================================
// The strings in blocks, and the board that they play on
// ===========================================================================================================

/// A block in the contract's order, on one thread.
struct Loop {
  /// local: struck keys are told how the board answers them.
  explicit Loop(const Keys& keys, bool local = true)
      : host(keys.strings() * keys.axes),
        board(host.bank, LoopRows{keys.strings(), keys.axes}),
        arena(LoopStrings::required_bytes(keys.sources, keys.axes)) {
    std::vector<bdsm::la::Dd> scratch(LoopStrings::scratch(keys.sources));
    REQUIRE(strings.init(arena, keys.sources, keys.axes) == Status::ok);
    REQUIRE(arena.used() == LoopStrings::required_bytes(keys.sources, keys.axes));
    REQUIRE(strings.build(keys.sources, kT, scratch) == Status::ok);
    strings.ask(Asks::all);  // what is played here is held against exact solutions
    REQUIRE(strings.rows() == board.rows());
    std::vector<double> z(strings.rows().numbers());
    for (const LoopDampers which : {LoopDampers::up, LoopDampers::down}) {
      strings.answers(which, z.data());
      REQUIRE(board.close_loop(which, z.data()) == Status::ok);
      for (int k = 0; local && k < strings.keys(); ++k) {
        std::array<int, bdsm::kLoopKeyRows> row{};
        const int n = strings.rows_of(k, row.data());
        std::vector<double> answers(at(n * n, 0));
        board.local(which, row.data(), n, answers.data());
        strings.set_local(k, which, answers.data());
      }
    }
    run_all(DenseBoard::kFar);
  }
  /// The strings go on from these motions.
  void start(const std::vector<Motion>& from) {
    for (int s = 0; s < strings.strings(); ++s)
      strings.set_state(s, from[at(s)].state.data(), from[at(s)].place, from[at(s)].speed);
  }
  /// The block's sound: d and e of all rows stand afterwards. Whoever is irregular is asked until he has
  /// nothing new to say, but `most_asks` times at most.
  void play(int most_asks = 40) {
    const LoopDampers which = strings.choose_loop();
    strings.use_loop(which);
    board.use(which);
    run(LoopPhase::pulls);
    board.set_pulls(strings.pulls());
    run_all(DenseBoard::kClosing);
    const int n = strings.irregular();
    std::vector<double> said(at(n, 0), 0.0), more(said);
    double largest = 0.0;
    for (std::size_t i = 0; i < strings.rows().numbers(); ++i)
      largest = std::max(largest, std::fabs(strings.pulls()[i]));
    asks = 0;
    for (double news = largest; n > 0 && (asks == 0 || news > 1e-13 * largest) && asks < most_asks; ++asks) {
      strings.give_moves(board.moves());
      run(LoopPhase::deviation);
      news = 0.0;
      for (int i = 0; i < n; ++i)
        for (int m = 0; m < kB; ++m) {
          const double now = strings.deviations()[at(strings.irregular_rows()[i], m)];
          more[at(i, m)] = now - said[at(i, m)];
          said[at(i, m)] = now;
          news = std::max(news, std::fabs(more[at(i, m)]));
          largest = std::max(largest, std::fabs(now));
        }
      board.more_pull(strings.irregular_rows(), n, more.data());
      run_all(DenseBoard::kFinish);
    }
    strings.give_moves(board.moves());
  }
  /// What is left to do when the block's sound stands.
  void finish() {
    run(LoopPhase::finish);
    run_all(DenseBoard::kFar);
  }
  /// The strings' list of a phase, in order or, with `shuffled`, in any.
  void run(LoopPhase phase) {
    std::vector<int> units(at(strings.begin(phase)));
    std::iota(units.begin(), units.end(), 0);
    if (shuffled) std::shuffle(units.begin(), units.end(), rng);
    for (const int u : units) strings.run_unit(phase, u);
  }
  template <class Steps>
  void run_all(const Steps& steps) {
    for (const auto step : steps)
      for (int u = 0; u < board.units(step); ++u) board.run(step, u);
  }
  [[nodiscard]] double energy() const { return strings.energy() + board.energy(); }

  Bank host;
  DenseBoard board;
  bdsm::HeapArena arena;
  LoopStrings strings;
  int asks = 0;  ///< in the last block
  bool shuffled = false;
  std::mt19937_64 rng{5};
};

/// The largest distance of a string's motion from the reference's, over all strings and directions: the
/// square root of the energy of the difference over that of the motion.
inline double motions_apart(const LoopStrings& strings, const Stepped& stepped) {
  double most = 0.0;
  for (int i = 0; i < 2 * strings.strings(); ++i) {
    // Its two directions first, then the string along itself, if it is there and has moved at all.
    const int s = i / 2;
    const bool rod = i % 2 == 1;
    if (rod && (strings.along(s) == nullptr || strings.along(s)->asleep())) continue;
    const PairBody& body = (rod ? *strings.along(s) : strings.string(s)).body();
    std::vector<double> state(at(bdsm::pair_state_size(body.partials())));
    rod ? strings.along(s)->free_state(state.data()) : strings.free_state(s, state.data());
    for (int t = rod ? kD : 0; t < (rod ? kD + 1 : kD); ++t) {
      const std::vector<double> want = stepped.state(stepped.rows.row(s, t));
      double all = 0.0, off = 0.0;
      for (int n = 0; n < body.partials(); ++n)
        for (const auto& [j, by] : {std::pair{bdsm::pair_place(n) + t % kD, body.stiffness(n)},
                                    std::pair{bdsm::pair_speed(n) + t % kD, body.source().mass[at(n)]}}) {
          all += by * want[at(j)] * want[at(j)];
          off += by * (state[at(j)] - want[at(j)]) * (state[at(j)] - want[at(j)]);
        }
      most = std::max(most, std::sqrt(off / all));
    }
  }
  return most;
}

}  // namespace looprig
