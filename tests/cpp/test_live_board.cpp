// -- Tests / LiveBoard: the board for live playing, from its table ------------------------------------------
// OBJECT:    the tests of bdsm/assemblies/live_board.hpp: whether the rows, patterns and points of a table
//            come out as they went in, whether its modes are the full board's, what gives way at rest, and
//            which tables are refused.
// INVARIANT: the tables are made here, of boards whose every number is known; what the class says is held
//            against plain sums over those numbers, or against the full board made of the same modes.
// ENFORCED:  by construction (each case names its comparison and where its tolerance comes from).
// SEE:       bdsm/assemblies/live_board.hpp (the form); made_live_board.hpp (the tables); test_full_board.cpp
//            (why a mode's level is what it is); test_live_blocks.cpp (the same board in time); ADR-0012 3.
//
// Why it matters. Between a string and a mode stand four points, their rows and the band's patterns, each
// with a table of weights. A row taken for its neighbor still sounds like a piano. So the weights here are
// random, and every string's end is asked how fast it moves with every mode.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_live_board.hpp"
#include "made_table.hpp"
#include "test_util.hpp"

namespace {

using bdsm::LiveBoard;
using bdsm::Status;
using bdsmtest::MadeLive;
using bdsmtest::MadeTable;
constexpr double kPi = bdsmtest::kPi;

/// A table opened, and the board made of it.
struct Built {
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> arena;
  LiveBoard board;
  Status status = Status::not_ready;

  Built(const MadeTable& t, double fs) : file(t.file()) {
    if (table.open(file) != Status::ok) return;
    arena = std::make_unique<bdsm::HeapArena>(LiveBoard::required_bytes(table));
    status = board.init(*arena, table, fs);
  }
};

/// What a mode gives way at rest as it is stepped, for a weight of 1 [m/N]: it rests where c_q q = y0 f.
double rest(const bdsm::ModeCoeffs& c) { return c.y0 / c.c_q; }

}  // namespace

// ===========================================================================================================
// From the table to the strings
// ===========================================================================================================

// Claim: the board has the table's rows, bands and strings; a mode's level multiplies everything that it
// moves by one factor; and a string's end, through its points, its rows and the patterns, moves with every
// mode as the table's plain sums say. The points stand run by run. Method: a random board of 84 modes, 26
// rows, 34 points and 14 ends. The tolerance is the rounding of sums of some 400 products. Measured: 4e-16.
TEST_CASE("live board: rows, points and patterns are the table's", "[live_board]") {
  const MadeLive m(1);
  Built x(m.table(), 48000.0);
  REQUIRE(x.status == Status::ok);
  const LiveBoard& b = x.board;
  REQUIRE((b.ready() && b.fs() == 48000.0));
  REQUIRE((b.modes() == 84 && b.rows() == 26 && b.points() == 34 && b.bands() == 3 && b.strings() == 7));
  CHECK((b.mics() == 2 && b.own_modes() == 5 + LiveBoard::kGiveModes));

  double most = 0.0, row = 0.0, end = 0.0;
  std::vector<double> level;
  for (int n = 0; n < b.modes(); ++n) {
    int loud = 0;  // the row that the mode moves most, to read its level from
    for (int r = 1; r < b.rows(); ++r)
      if (std::fabs(m.row(r, n)) > std::fabs(m.row(loud, n))) loud = r;
    level.push_back(b.row_weight(loud, n) / m.row(loud, n));
    CHECK((level.back() > 1.0 && level.back() < 1.3));  // 1 / cos(pi f / fs), 1.26 at 10 kHz
    for (int r = 0; r < b.rows(); ++r)
      row = std::max(row, std::fabs(b.row_weight(r, n) / level.back() - m.row(r, n)));
    for (int i = 0; i < 2 * b.strings(); ++i) {
      double s = 0.0;
      for (int r = 0; r < b.rows(); ++r) s += b.end_weight(i, r) * b.row_weight(r, n);
      most = std::max(most, std::fabs(m.end(i, n)));
      end = std::max(end, std::fabs(s / level.back() - m.end(i, n)));
    }
  }
  CAPTURE(row, end, most);
  CHECK((row < 1e-14 && end < 1e-14 * most));

  int rows = 0, points = 0;
  for (int k = 0; k < LiveBoard::kRuns; ++k) {
    const bdsm::LiveRun run = b.run(k);
    CHECK((run.row == rows && run.point == points));
    CHECK((run.rows == m.size.rows[k] && run.points == m.size.points[k]));
    CHECK(run.weight.size() == static_cast<std::size_t>(run.rows * run.points));
    rows += run.rows, points += run.points;
  }
  CHECK((rows == b.rows() && points == b.points()));
  // The last string has two points and two empty places.
  CHECK((b.reads(6).weight[1] != 0.0 && b.reads(6).weight[2] == 0.0 && b.reads(6).weight[3] == 0.0));
  CHECK((b.string_of(21, 0) == 0 && b.string_of(40, 1) == 2 && b.string_of(60, 2) == 5));
  CHECK((b.string_of(21, 1) == -1 && b.string_of(22, 0) == -1 && b.string_of(109, 0) == -1));
  CHECK((b.strings_of_key(0) == 1 && b.strings_of_key(39) == 3 && b.strings_of_key(1) == 0));
}

// Claim: below the split the live board's modes are the full board's: the same step, the same level at the
// strings and at the microphones. So what is known of the full board's modes (test_full_board.cpp) holds
// here. Method: the full table of the same modes, with the weights that the live board's plain sums give
// each string; the full board made of it with every mode at its level at resonance. Steps and microphones
// bit for bit, the strings' weights to the rounding of the sums; at three rates.
TEST_CASE("live board: its modes are the full board's", "[live_board]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const MadeLive m(2);
  Built x(m.table(), fs);
  REQUIRE(x.status == Status::ok);

  bdsmtest::Known known;
  known.freq_hz = m.freq_hz, known.decay_per_s = m.decay_per_s, known.mass_kg = m.mass_kg;
  known.note = m.size.note, known.unison = m.size.unison;
  known.weight.resize(known.ports());
  for (std::size_t i = 0; i < known.ports(); ++i)
    for (int n = 0; n < m.modes; ++n) known.weight[i].push_back(m.end(static_cast<int>(i), n));
  for (std::size_t j = 0; j < 2; ++j) {
    const auto at = static_cast<std::ptrdiff_t>(j) * m.modes;
    known.mic_accel.emplace_back(m.mic_accel.begin() + at, m.mic_accel.begin() + at + m.modes);
    known.mic_vel.emplace_back(m.mic_vel.begin() + at, m.mic_vel.begin() + at + m.modes);
  }
  const std::vector<std::byte> file = known.table().file();
  bdsm::ModeTable table;
  REQUIRE(table.open(file) == Status::ok);
  bdsm::HeapArena plan(bdsm::FullBoard::required_bytes(table, fs));
  bdsm::FullBoard full;
  REQUIRE(full.init(plan, table, fs, bdsm::FullBoard::kEveryMode) == Status::ok);
  const bdsm::BoardDescription d = full.description();
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<double>::required_bytes(d));
  bdsm::TwoAxisBridge<double> bridge;
  REQUIRE(bridge.init(arena, d, fs) == Status::ok);
  const bdsm::ModalBank<double>& bank = bridge.board();
  REQUIRE(d.modes >= m.modes);

  bool same = true;
  double off = 0.0, most = 0.0;
  const auto all = static_cast<std::size_t>(d.modes);
  for (int n = 0; n < m.modes; ++n) {
    const bdsm::ModeCoeffs& c = x.board.mode(n);
    const auto k = static_cast<std::size_t>(n);
    bdsm::ModeCoeffs w;  // as the bridge designs the mode from the full board's description
    REQUIRE(bdsm::design_resonant_mode(d.freq_hz[k], d.decay_per_s[k], d.mass_kg[k], fs, d.role[k], w) ==
            Status::ok);
    same = same && c.c_q == w.c_q && c.delta == w.delta && c.y0 == w.y0 && c.mass == w.mass &&
           c.stiffness == w.stiffness && c.damping == w.damping && w.c_q == bank.c_q(n);
    for (std::size_t j = 0; j < 2; ++j) {
      const std::size_t at = j * all + k;
      same = same && x.board.mic_acceleration(static_cast<int>(j), n) == d.mic_accel[at] &&
             x.board.mic_velocity(static_cast<int>(j), n) == d.mic_vel[at];
    }
    for (int i = 0; i < 2 * m.strings(); ++i) {
      double s = 0.0;
      for (int r = 0; r < m.rows; ++r) s += x.board.end_weight(i, r) * x.board.row_weight(r, n);
      most = std::max(most, std::fabs(bank.weight(i, n)));
      off = std::max(off, std::fabs(s - bank.weight(i, n)));
    }
  }
  CAPTURE(fs, off / most);
  CHECK(same);
  CHECK(off < 1e-14 * most);  // measured: 4e-16
}

// ===========================================================================================================
// At rest
// ===========================================================================================================

// Claim: pushed slowly, a key's strings give way as the table says the whole board does: as its modes below
// the split do by themselves, and by `key.give_above` more. For a key with three strings one direction is
// left out, the one that gives the least, and give_left_out() says how much that is. Method: from the
// coefficients of all modes as they are stepped, those below the split and the key's own, against the
// table's numbers; keys of one, two and three strings, in both directions. The tolerance is rounding, of the
// largest give. Measured: 2e-16.
TEST_CASE("live board: at rest every key gives what the table says", "[live_board]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const MadeLive m(3);
  Built x(m.table(), fs);
  REQUIRE(x.status == Status::ok);
  const LiveBoard& b = x.board;
  const auto want = [&](int direction, int key, int i, int j, int ei, int ej) {
    double c = m.give_above[static_cast<std::size_t>((direction * 88 + key) * 9 + 3 * i + j)];
    for (int n = 0; n < m.modes; ++n) {
      const auto k = static_cast<std::size_t>(n);
      const double omega = 2.0 * kPi * m.freq_hz[k];
      c += m.end(ei, n) * m.end(ej, n) / (m.mass_kg[k] * omega * omega);
    }
    return c;
  };
  const auto got = [&](int ei, int ej) {
    double c = 0.0;
    for (int n = 0; n < b.modes(); ++n) {
      double wi = 0.0, wj = 0.0;
      for (int r = 0; r < b.rows(); ++r)
        wi += b.end_weight(ei, r) * b.row_weight(r, n), wj += b.end_weight(ej, r) * b.row_weight(r, n);
      c += wi * wj * rest(b.mode(n));
    }
    for (int k = 0; k < b.own_modes(); ++k)
      c += b.own_weight(ei, k) * b.own_weight(ej, k) * rest(b.own_mode(k));
    return c;
  };
  double left_out = 0.0, worst = 0.0;
  for (int direction = 0; direction < 2; ++direction)
    for (const int note : {21, 40, 60, 108}) {
      const int key = note - 21, u = b.strings_of_key(key);
      const int first = direction * b.strings() + b.string_of(note, 0);
      double d[9] = {}, value[3], work[3], size = 0.0;
      for (int i = 0; i < u; ++i)
        for (int j = 0; j < u; ++j) {
          const double w = want(direction, key, i, j, first + i, first + j);
          d[i * u + j] = w - got(first + i, first + j);
          size = std::max(size, w);
        }
      REQUIRE(bdsm::la::symmetric_eigen(d, u, value, work));
      // What is short of the table's give: nothing, but for one direction of three strings.
      for (int i = 0; i < u; ++i) {
        INFO(fs << ", note " << note << ", direction " << direction << ": " << value[i] / size);
        if (u == 3 && i == 2) {
          CHECK(value[i] > 1e-3 * size);
          left_out = std::max(left_out, value[i]);
        } else {
          worst = std::max(worst, std::fabs(value[i]) / size);
        }
      }
    }
  CAPTURE(worst);
  CHECK(worst < 1e-14);
  CHECK(std::fabs(b.give_left_out() / left_out - 1.0) < 1e-9);
  CHECK(b.most_give() > left_out);
}

// Claim: where the modes, as they are stepped, give more at rest than the whole board, no spring that pushes
// back is made of it: the give modes stay still, and the report says how much is left. Method: a table that
// has nothing give way above the split.
TEST_CASE("live board: a spring that would give energy is left out", "[live_board]") {
  MadeLive m(4);
  for (double& x : m.give_above) x = 0.0;
  Built x(m.table(), 48000.0);
  REQUIRE(x.status == Status::ok);
  for (int i = 0; i < 2 * m.strings(); ++i)
    for (int k = m.size.slices; k < x.board.own_modes(); ++k) CHECK(x.board.own_weight(i, k) == 0.0);
  CHECK((x.board.most_give() == 0.0 && x.board.give_left_out() > 0.0));
}

// Claim: the give modes lie at 0.449 of the sample rate, fall by 60 dB in 10 ms, are exact at rest and
// silent; the broad ones are the table's, at their level, the same for every key. Method: the coefficients
// against the design's, the microphones' weights against the table's.
TEST_CASE("live board: each key's own modes", "[live_board]") {
  const MadeLive m(5);
  Built x(m.table(), 48000.0);
  REQUIRE(x.status == Status::ok);
  const LiveBoard& b = x.board;
  bdsm::ModeCoeffs give;
  REQUIRE(bdsm::design_resonant_mode(0.449 * 48000.0, 3.0 * std::log(10.0) / 0.010, 1.0, 48000.0,
                                     bdsm::ModeRole::quasistatic, give) == Status::ok);
  for (int k = m.size.slices; k < b.own_modes(); ++k)
    CHECK((b.own_mode(k).c_q == give.c_q && b.own_mode(k).delta == give.delta));
  for (int j = 0; j < 2; ++j)
    for (int direction = 0; direction < 2; ++direction)
      for (int key = 0; key < 88; ++key)
        for (int k = 0; k < b.own_modes(); ++k) {
          const double w = b.own_mic_acceleration(j, direction, key, k);
          if (k >= m.size.slices) {
            CHECK(w == 0.0);
            continue;
          }
          // The level of an acceleration heard: x / sin x at the frequency with the mode's loss.
          const auto s = static_cast<std::size_t>(k);
          const double lost = m.own_decay_per_s[s] / (2.0 * kPi);
          const double at = kPi * std::sqrt(m.own_freq_hz[s] * m.own_freq_hz[s] - lost * lost) / 48000.0;
          const double told = m.own_mic[static_cast<std::size_t>(((j * 2 + direction) * 88 + key) * 5 + k)];
          CHECK(std::fabs(w - told * at / std::sin(at)) <= 1e-14 * std::fabs(w));
        }
}

// ===========================================================================================================
// What is refused
// ===========================================================================================================

// Claim: a full board's table is told from a live one's; a rate at which a mode would lie above 0.449 of it
// is refused, and the least one that is taken is least_fs_hz(); a small arena is out of memory; and none of
// these leaves a board behind.
TEST_CASE("live board: rates, memory, and a full board's table", "[live_board]") {
  const MadeLive m(6);
  Built x(m.table(), 48000.0);
  REQUIRE(x.status == Status::ok);
  CHECK(LiveBoard::is_live(x.table));
  const double least = LiveBoard::least_fs_hz(x.table);
  CHECK(std::fabs(least * LiveBoard::kGiveAt / m.own_freq_hz.back() - 1.0) < 1e-9);
  bdsm::HeapArena memory(4 * LiveBoard::required_bytes(x.table));
  for (const double fs : {0.0, -48000.0, 0.999 * least, std::nan(""), HUGE_VAL}) {
    LiveBoard b;
    CHECK(b.init(memory, x.table, fs) == Status::invalid_argument);
    CHECK_FALSE(b.ready());
  }
  LiveBoard b;
  CHECK(b.init(memory, x.table, least) == Status::ok);
  bdsm::HeapArena small(LiveBoard::required_bytes(x.table) / 2);
  CHECK(b.init(small, x.table, 48000.0) == Status::out_of_memory);
  CHECK_FALSE(b.ready());

  bdsmtest::Known k;
  k.freq_hz = {100.0}, k.decay_per_s = {1.0}, k.mass_kg = {1.0};
  k.weight.assign(k.ports(), {1.0});
  Built full(k.table(), 48000.0);
  CHECK_FALSE(LiveBoard::is_live(full.table));
  CHECK(LiveBoard::required_bytes(full.table) == 0);
  CHECK(LiveBoard::least_fs_hz(full.table) == 0.0);
  CHECK(full.status == Status::invalid_argument);
}

// ===========================================================================================================
// Written out
// ===========================================================================================================

// Claim: written out for every string, the live board is the same board. Its weights are the plain sums, a
// key's own modes are felt at its own strings alone, and in time both forms move alike: the bridge that is
// built from the one, and the rows in blocks with the keys' own modes beside them from the other. Method:
// random pushes on all 14 ends for a tenth of a second; every end's speed and both microphones in every
// sample, as shares of their largest values. Measured: speeds 9e-15, sound 1e-15.
TEST_CASE("live board: written out for every string, the same board", "[live_board]") {
  const MadeLive m(8);
  Built x(m.table(), 48000.0);
  REQUIRE(x.status == Status::ok);
  const LiveBoard& b = x.board;
  const bdsm::LiveAtEveryString every(b);
  bdsm::HeapArena of_full(bdsm::FullBoard::required_bytes(every)), small(1 << 12);
  bdsm::FullBoard full;
  CHECK(full.init_from(small, every) == Status::out_of_memory);
  CHECK_FALSE(full.ready());
  REQUIRE(full.init_from(of_full, every) == Status::ok);
  const int below = b.modes(), own = b.own_modes(), ends = 2 * b.strings();
  const bdsm::BoardDescription d = full.description();
  // Four keys have strings, each with its own modes in two directions.
  REQUIRE((d.modes == below + 4 * 2 * own && d.segments == 7 && d.mics == 2 && full.fs() == 48000.0));
  CHECK((full.string_of(40, 1) == 2 && full.string_of(60, 2) == 5 && full.string_of(60, 3) == -1));
  CHECK((full.mic_place_m(1)[0] == 1.0 && full.mic_place_m(1)[2] == 1.5));

  // 1. The weights.
  const auto weight = [&d](int i, int n) {
    const auto at = static_cast<std::size_t>(i % d.segments * d.modes + n);
    return i < d.segments ? d.w_vertical[at] : d.w_horizontal[at];
  };
  double off = 0.0, most = 0.0;
  for (int i = 0; i < ends; ++i) {
    for (int n = 0; n < below; ++n) {
      double s = 0.0;
      for (int r = 0; r < b.rows(); ++r) s += b.end_weight(i, r) * b.row_weight(r, n);
      off = std::max(off, std::fabs(weight(i, n) - s)), most = std::max(most, std::fabs(s));
    }
    int felt = 0;
    for (int n = below; n < d.modes; ++n) felt += weight(i, n) != 0.0 ? 1 : 0;
    CHECK((felt >= own - LiveBoard::kGiveModes && felt <= own));
  }
  CHECK(off < 1e-14 * most);

  // 2. In time. One side: the bridge built from the description.
  using Bridge = bdsm::TwoAxisBridge<double>;
  bdsm::HeapArena of_bridge(Bridge::required_bytes(d)), of_blocks(bdsm::LiveBlocks::required_bytes(b, 1));
  Bridge bridge;
  REQUIRE(bridge.init(of_bridge, d, 48000.0) == Status::ok);
  // The other: the rows in blocks, and every key's own modes, one after the other.
  bdsm::LiveBlocks blocks;
  REQUIRE(blocks.init(of_blocks, b, 1) == Status::ok);
  std::vector<double> q(static_cast<std::size_t>(d.modes)), v(q.size());
  std::vector<double> a(static_cast<std::size_t>(b.rows())), f(a.size()),
      push(static_cast<std::size_t>(ends));
  std::mt19937_64 rng(3);
  std::normal_distribution<double> g;
  const double h = 0.5 / 48000.0;
  double apart = 0.0, fastest = 0.0, deaf = 0.0, loudest = 0.0;
  for (int k = 0; k < 4800; ++k) {
    for (double& y : push) y = g(rng);
    bridge.board().free_pass(nullptr);
    bridge.board().apply(push.data());
    double heard[2] = {};
    bridge.radiate(heard);

    if (k % 4 == 0) blocks.pass(), blocks.begin();
    blocks.free_moves(a.data());
    for (int r = 0; r < b.rows(); ++r) {
      double& y = f[static_cast<std::size_t>(r)];
      y = 0.0;
      for (int i = 0; i < ends; ++i) y += b.end_weight(i, r) * push[static_cast<std::size_t>(i)];
    }
    blocks.push(f.data());
    double sound[2] = {blocks.pressure(0), blocks.pressure(1)};
    std::vector<double> speed(static_cast<std::size_t>(ends));
    for (int i = 0; i < ends; ++i)
      for (int r = 0; r < b.rows(); ++r)
        speed[static_cast<std::size_t>(i)] += b.end_weight(i, r) * blocks.flow(r);
    for (int n = below; n < d.modes; ++n) {
      const auto at = static_cast<std::size_t>(n);
      const bdsm::ModeCoeffs& c = b.own_mode((n - below) % own);
      double u = 0.0;
      for (int i = 0; i < ends; ++i) u += weight(i, n) * push[static_cast<std::size_t>(i)];
      const double v1 = v[at] + c.y0 * u - c.c_q * (q[at] + h * v[at]) - c.delta * v[at];
      for (int j = 0; j < 2; ++j)
        sound[j] += d.mic_accel[static_cast<std::size_t>(j * d.modes + n)] * (v1 - v[at]) * 48000.0;
      q[at] += h * (v[at] + v1), v[at] = v1;
      for (int i = 0; i < ends; ++i) speed[static_cast<std::size_t>(i)] += weight(i, n) * v1;
    }
    for (int i = 0; i < ends; ++i) {
      const int port = i < d.segments ? bridge.vertical_port(i) : bridge.horizontal_port(i - d.segments);
      const double y = bridge.board().flow_end(port);
      apart = std::max(apart, std::fabs(y - speed[static_cast<std::size_t>(i)]));
      fastest = std::max(fastest, std::fabs(y));
    }
    for (int j = 0; j < 2; ++j)
      deaf = std::max(deaf, std::fabs(heard[j] - sound[j])), loudest = std::max(loudest, std::fabs(heard[j]));
  }
  CAPTURE(apart / fastest, deaf / loudest);
  CHECK(apart < 1e-13 * fastest);
  CHECK(deaf < 1e-13 * loudest);
}

// Claim: a table that is not whole, or holds what no board can, is refused by the name of its array, and
// nothing is built. Method: every array missing, a row short, and with one wrong value, one at a time. Where
// an array is short that gives others their size, the next one is named.
TEST_CASE("live board: a table that is no live board's is refused by name", "[live_board]") {
  const MadeLive m(7);
  const MadeTable good = m.table();
  const double nan = std::nan("");
  const auto n = static_cast<std::size_t>(m.modes), rows = static_cast<std::size_t>(m.rows);
  const auto points = static_cast<std::size_t>(m.points);
  using Change = std::function<void(MadeTable&)>;
  std::vector<std::pair<std::string, Change>> wrong;
  // 1. Missing. A band's arrays are named for all bands together.
  for (const char* name :
       {"mode.complete_to_hz", "mode.freq_hz",     "mode.decay_per_s", "mode.mass_kg",
        "mode.role",           "string.note",      "string.unison",    "string.point",
        "string.point_weight", "point.bridge",     "point.axis",       "point.row_weight",
        "row.bridge",          "row.axis",         "band.first_mode",  "band.patterns",
        "own.freq_hz",         "own.decay_per_s",  "own.weight",       "own.mic_acceleration",
        "key.give_above",      "mic.acceleration", "mic.velocity",     "mic.place_m"})
    wrong.emplace_back(name, [name](MadeTable& t) { t.drop(name); });
  for (const char* what : {"weight", "row_weight"})
    wrong.emplace_back(std::string("band<b>.") + what,
                       [what](MadeTable& t) { t.drop(std::string("band2.") + what); });
  // 2. A row short: the array, and the one that is named.
  for (const auto& [array, named] :
       std::vector<std::pair<const char*, const char*>>{{"mode.freq_hz", "mode.decay_per_s"},
                                                        {"mode.mass_kg", "mode.mass_kg"},
                                                        {"mode.role", "mode.role"},
                                                        {"string.note", "string.unison"},
                                                        {"string.point", "string.point"},
                                                        {"string.point_weight", "string.point_weight"},
                                                        {"point.bridge", "point.axis"},
                                                        {"point.row_weight", "point.row_weight"},
                                                        {"row.bridge", "row.axis"},
                                                        {"band.first_mode", "band.first_mode"},
                                                        {"band.patterns", "band.patterns"},
                                                        {"band0.weight", "band<b>.weight"},
                                                        {"band1.row_weight", "band<b>.row_weight"},
                                                        {"own.freq_hz", "own.decay_per_s"},
                                                        {"own.weight", "own.weight"},
                                                        {"own.mic_acceleration", "own.mic_acceleration"},
                                                        {"key.give_above", "key.give_above"},
                                                        {"mic.acceleration", "mic.velocity"},
                                                        {"mic.place_m", "mic.place_m"}})
    wrong.emplace_back(named, [it = std::string(array)](MadeTable& t) { t.shorten(it); });
  // 3. One wrong value.
  const auto numbers = [&](const char* named, const char* name, std::size_t r, std::size_t c,
                           std::vector<double> x, std::size_t at, double value) {
    x[at] = value;
    wrong.emplace_back(named, [=](MadeTable& t) { t.numbers(name, r, c, x); });
  };
  const auto bytes = [&](const char* name, std::size_t r, std::size_t c, std::vector<std::uint8_t> x,
                         std::size_t at, std::uint8_t value) {
    x[at] = value;
    wrong.emplace_back(name, [=](MadeTable& t) { t.bytes(name, r, c, x); });
  };
  numbers("mode.complete_to_hz", "mode.complete_to_hz", 1, 1, {1.0}, 0, 0.0);
  numbers("mode.freq_hz", "mode.freq_hz", n, 1, m.freq_hz, 3, 50.0);  // not ascending
  numbers("mode.decay_per_s", "mode.decay_per_s", n, 1, m.decay_per_s, 0, 2.0 * kPi * m.freq_hz[0]);
  numbers("mode.mass_kg", "mode.mass_kg", n, 1, m.mass_kg, 5, 0.0);
  bytes("mode.role", n, 1, std::vector<std::uint8_t>(n, 0), 7, 9);
  bytes("string.note", 7, 1, m.size.note, 6, 109);
  bytes("string.unison", 7, 1, m.size.unison, 2, 0);
  bytes("string.point", 14, 4, m.string_point, 9, static_cast<std::uint8_t>(m.points));
  numbers("string.point_weight", "string.point_weight", 14, 4, m.string_point_weight, 55, nan);
  numbers("point.row_weight", "point.row_weight", points, rows, m.point_row_weight, 0, HUGE_VAL);
  numbers("band.first_mode", "band.first_mode", 4, 1, {0.0, 5.0, 14.0, 84.0}, 1, 5.5);
  numbers("band.first_mode", "band.first_mode", 4, 1, {0.0, 5.0, 14.0, 84.0}, 1, 14.0);
  numbers("band.first_mode", "band.first_mode", 4, 1, {0.0, 5.0, 14.0, 84.0}, 3, 83.0);
  bytes("band.patterns", 3, 4, {3, 4, 2, 3, 2, 3, 0, 2, 5, 9, 6, 10}, 11, 11);
  wrong.back().first = "band<b>.weight";  // which then has a column too few
  numbers("band<b>.weight", "band2.weight", 70, 30, m.band[2].weight, 2099, nan);
  numbers("own.weight", "own.weight", 14, 5, m.own_weight, 69, nan);
  numbers("key.give_above", "key.give_above", 176, 9, m.give_above, 1583, HUGE_VAL);
  numbers("mic.velocity", "mic.velocity", 2, n, m.mic_vel, 0, nan);
  // A row of another run: a point that reads across the bridges, a pattern that moves both.
  const auto last = rows - 1;  // of the run across, on the treble bridge
  numbers("point.row_weight", "point.row_weight", points, rows, m.point_row_weight, last, 1.0);
  numbers("band<b>.row_weight", "band1.row_weight", rows, 7, m.band[1].row_weight, last * 7, 1.0);
  bytes("row.bridge", rows, 1, std::vector<std::uint8_t>(rows, 0), last, 2);
  wrong.emplace_back("row.bridge", [&](MadeTable& t) {  // the runs in another order
    std::vector<std::uint8_t> bridge(rows, 1);
    bridge[last] = 0;
    t.bytes("row.bridge", bridge);
    t.bytes("row.axis", std::vector<std::uint8_t>(rows, 0));
  });

  REQUIRE(Built(good, 48000.0).status == Status::ok);
  for (const auto& [name, change] : wrong) {
    MadeTable t = good;
    change(t);
    Built x(t, 48000.0);
    const char* const field = LiveBoard::invalid_table_field(x.table);
    INFO(name << ": " << (field != nullptr ? field : "taken"));
    CHECK((field != nullptr && std::string(field) == name));
    CHECK((x.status == Status::invalid_argument && !x.board.ready()));
    CHECK(LiveBoard::required_bytes(x.table) == 0);
  }
}

// Claim: whatever a file holds, it is refused or a board is made of it, and nothing is read or written where
// it should not be (the sanitizers watch). Method: one to four random bytes changed, anywhere in the file,
// 400 times.
TEST_CASE("live board: a file with wrong bytes does no harm", "[live_board]") {
  const std::vector<std::byte> good = MadeLive(8).table().file();
  std::mt19937_64 rng(1);
  int refused = 0, taken = 0;
  for (int i = 0; i < 400; ++i) {
    std::vector<std::byte> file = good;
    // Every second time in the first eighth: the directory, the frequencies, who reads what.
    const std::size_t reach = i % 2 == 0 ? file.size() : file.size() / 8;
    for (int k = 0; k <= i % 4; ++k) file[rng() % reach] = static_cast<std::byte>(rng() & 255);
    bdsm::ModeTable table;
    if (table.open(file) != Status::ok) {
      ++refused;
      continue;
    }
    bdsm::HeapArena arena(LiveBoard::required_bytes(table));
    LiveBoard board;
    const Status s = board.init(arena, table, 48000.0);
    CHECK(s != Status::out_of_memory);
    CHECK((s == Status::ok) == board.ready());
    ++(s == Status::ok ? taken : refused);
  }
  CAPTURE(refused, taken);
  CHECK((refused > 50 && taken > 50));
}
