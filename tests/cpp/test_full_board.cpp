// -- Tests / FullBoard: a board from its table, at the engine's sample rate ---------------------------------
// OBJECT:    the tests of bdsm/assemblies/full_board.hpp: which modes it carries, their level, the spring for
//            the others, and the tables it refuses.
// INVARIANT: every claim is about what a port does, held against the closed form of the continuous board that
//            the table describes; the tables are made here, of boards small enough to know everything about.
// ENFORCED:  by construction (each case names its comparison and where its tolerance comes from).
// SEE:       bdsm/assemblies/full_board.hpp (the three steps); test_mode_roles.cpp (the static anchor on
// which
//            the spring's modes rest, and the energy balance of a bank that has them); test_mode_table.cpp
//            (the file); tests/python/test_bridged_board.py (the board itself).
//
// Why it matters. A real table has 10,000 modes and 472 ports, and nobody can look at it and see whether a
// string will ring for as long as it should. What can go wrong between the table and the engine is in three
// places: a mode's level, which decides how fast the treble dies away; the spring, which decides its pitch;
// and the bookkeeping of ports, strings and rows.
//
// The boards here. A few strings, a few hundred modes at random frequencies up to 60 kHz with random weights.
// The table gets those below 21.6 kHz and the whole board's compliance at rest, as the generator writes it:
//
//   C = sum over ALL modes of w w^T / (m omega^2)
//
// so the modes from 21.6 to 60 kHz are in C and nowhere else: the spring has to stand for them.

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_table.hpp"
#include "test_util.hpp"

namespace {

using bdsm::ModeRole;
using bdsm::Status;
using bdsmtest::Known;
using bdsmtest::MadeTable;
using Complex = std::complex<double>;
constexpr double kPi = bdsmtest::kPi;

/// A board of `modes` modes at random between 60 Hz and `top` Hz, loss factor 0.02, with random weights.
Known random_board(int modes, double top, unsigned seed) {
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> at(60.0, top), mass(0.5, 2.0);
  std::normal_distribution<double> w;
  Known b;
  for (int n = 0; n < modes; ++n) b.freq_hz.push_back(at(rng));
  std::sort(b.freq_hz.begin(), b.freq_hz.end());
  for (const double f : b.freq_hz) {
    b.decay_per_s.push_back(0.02 * kPi * f);
    b.mass_kg.push_back(mass(rng));
  }
  const auto fill = [&](std::vector<std::vector<double>>& x, std::size_t rows) {
    x.assign(rows, {});
    for (std::vector<double>& r : x)
      for (int n = 0; n < modes; ++n) r.push_back(w(rng));
  };
  fill(b.weight, b.ports());
  fill(b.mic_accel, 2);
  fill(b.mic_vel, 2);
  return b;
}

/// A table's board, and the bridge that the engine steps, built from it.
struct Built {
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> plan, arena;
  bdsm::FullBoard board;
  bdsm::TwoAxisBridge<double> bridge;
  Status status = Status::not_ready;

  /// Without a level_to_hz: as init() makes a board that is told nothing about it.
  Built(const MadeTable& t, double fs, std::optional<double> level_to_hz = std::nullopt) : file(t.file()) {
    if (table.open(file) != Status::ok) return;
    plan = std::make_unique<bdsm::HeapArena>(bdsm::FullBoard::required_bytes(table, fs));
    status = level_to_hz ? board.init(*plan, table, fs, *level_to_hz) : board.init(*plan, table, fs);
    if (status != Status::ok) return;
    const bdsm::BoardDescription d = board.description();
    arena = std::make_unique<bdsm::HeapArena>(bdsm::TwoAxisBridge<double>::required_bytes(d));
    status = bridge.init(*arena, d, fs);
  }
  [[nodiscard]] const bdsm::ModalBank<double>& bank() const { return bridge.board(); }
  /// What the engine's bank gives at rest between two ports [m/N], from its coefficients: a mode comes to
  /// rest where c_q q = y0 w e, so it gives y0 / c_q per unit of its own force.
  [[nodiscard]] double at_rest(int a, int b) const {
    double c = 0.0;
    for (int n = 0; n < bank().modes(); ++n)
      c += bank().weight(a, n) * bank().weight(b, n) * bank().y0(n) / bank().c_q(n);
    return c;
  }
};

}  // namespace

// ===========================================================================================================
// At rest
// ===========================================================================================================

// Claim: pushed slowly, every place gives as much as the whole board of the table does, with all the modes
// above the sample rate's reach, between any two ports. Method: 40 modes below 21.6 kHz and 360 above, up to
// 60 kHz, so the modes above hold more of the give than the carried ones have too much, and nothing need be
// refused; at 44.1, 48 and 96 kHz, with the modes above 16 kHz exact at rest, as init() makes them, and with
// every mode at its level at resonance. At 44.1 kHz the table's modes above 19.8 kHz go into the spring too;
// at 96 kHz the board still ends at 21.6 kHz, where its table does, and the spring holds all from there up.
// The tolerance is the rounding of sums over 400 modes. The spring's modes themselves lie where the engine's
// range ends, are gone in 10 ms, and no microphone hears them: they stand for a give and not for a sound.
// Then the same by stepping: 1 N held at one port for 0.2 s moves every port to that place, after which the
// slowest mode has settled to 1.4e-5 of its way.
TEST_CASE("full board: at rest every place gives what the table says", "[full_board]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const double level_to_hz = GENERATE(bdsm::FullBoard::kStringsEndHz, bdsm::FullBoard::kEveryMode);
  Known k = random_board(40, 21600.0, 5);
  const Known above = random_board(360, 60000.0 - 21600.0, 6);
  for (std::size_t n = 0; n < above.freq_hz.size(); ++n) {
    k.freq_hz.push_back(above.freq_hz[n] + 21600.0);
    k.decay_per_s.push_back(0.02 * kPi * k.freq_hz.back());
    k.mass_kg.push_back(above.mass_kg[n]);
    for (std::size_t p = 0; p < k.ports(); ++p) k.weight[p].push_back(above.weight[p][n]);
    for (std::size_t j = 0; j < 2; ++j) {
      k.mic_accel[j].push_back(above.mic_accel[j][n]);
      k.mic_vel[j].push_back(above.mic_vel[j][n]);
    }
  }
  const std::vector<double> c = k.compliance();
  Built b(k.table(), fs, level_to_hz);
  REQUIRE(b.status == Status::ok);
  const bdsm::FullBoard::Report& r = b.board.report();
  const double top = std::min(0.45 * fs, 21600.0);
  CHECK(r.carried == std::count_if(k.freq_hz.begin(), k.freq_hz.end(), [&](double f) { return f < top; }));
  CHECK(r.spring == 12);  // every direction of the 12 ports
  CHECK(r.refused == 0);
  CHECK(r.least_m_n > 0.0);
  CHECK(r.static_error == 0.0);
  const auto p = static_cast<int>(k.ports());
  double worst = 0.0, carried_alone = 0.0;
  for (int i = 0; i < p; ++i)
    for (int j = 0; j < p; ++j) {
      const auto at = [&](int x, int y) { return c[static_cast<std::size_t>(x * p + y)]; };
      const double size = std::sqrt(at(i, i) * at(j, j));
      worst = std::fmax(worst, std::fabs(b.at_rest(i, j) - at(i, j)) / size);
      double without = 0.0;
      for (int n = 0; n < r.carried; ++n)
        without += b.bank().weight(i, n) * b.bank().weight(j, n) * b.bank().y0(n) / b.bank().c_q(n);
      carried_alone = std::fmax(carried_alone, std::fabs(without - at(i, j)) / size);
    }
  INFO("at " << fs << ": within " << worst << " of the table; without the spring " << carried_alone);
  CHECK(worst < 1e-14);         // measured: 6e-16
  CHECK(carried_alone > 0.05);  // so the spring has something to do: a tenth of the give is its
  const bdsm::BoardDescription d = b.board.description();
  REQUIRE(d.modes == r.carried + r.spring);
  for (int i = r.carried; i < d.modes; ++i) {
    const auto n = static_cast<std::size_t>(i), all = static_cast<std::size_t>(d.modes);
    CHECK(d.role[n] == ModeRole::quasistatic);
    CHECK(d.freq_hz[n] == 0.449 * fs);
    CHECK(std::fabs(std::exp(-0.010 * d.decay_per_s[n]) / 1e-3 - 1.0) < 1e-12);
    for (std::size_t j = 0; j < 2; ++j)
      CHECK((d.mic_accel[j * all + n] == 0.0 && d.mic_vel[j * all + n] == 0.0));
  }

  std::vector<double> push(k.ports(), 0.0);
  push.at(3) = 1.0;
  for (int i = 0; i < static_cast<int>(0.2 * fs); ++i) {
    b.bridge.board().free_pass(push.data());
    b.bridge.board().apply(nullptr);
  }
  for (int i = 0; i < p; ++i) {
    const double size =
        std::sqrt(c[static_cast<std::size_t>(i * p + i)] * c[static_cast<std::size_t>(3 * p + 3)]);
    CHECK(std::fabs(b.bank().port_displacement(i) - c[static_cast<std::size_t>(i * p + 3)]) < 1e-4 * size);
  }
}

// Claim: where the carried modes, as they are stepped, give more at rest than the whole board, nothing
// negative is put in to correct it: those directions are left out, and the report says how far off the board
// then is. Method: a board that has no mode above the table's, so that all the spring could do is to take
// give away. Every direction is refused, and the error reported is that of the worst port, found by asking
// each. The worst direction gives at least as much too much as the worst port and at most as much as all.
TEST_CASE("full board: a spring that would give energy is refused, and reported", "[full_board]") {
  const Known k = random_board(60, 21600.0, 8);
  const std::vector<double> c = k.compliance();
  Built b(k.table(), 48000.0);
  REQUIRE(b.status == Status::ok);
  const bdsm::FullBoard::Report& r = b.board.report();
  CHECK(r.carried == 60);
  CHECK(r.spring == 0);
  CHECK(r.refused == 12);
  const auto p = static_cast<int>(k.ports());
  double off = 0.0, most = 0.0, all = 0.0;
  for (int i = 0; i < p; ++i) {
    const double more = b.at_rest(i, i) - c[static_cast<std::size_t>(i * p + i)];
    off = std::fmax(off, more / c[static_cast<std::size_t>(i * p + i)]);
    most = std::fmax(most, more);
    all += more;
  }
  CHECK(off > 1e-3);
  CHECK(std::fabs(r.static_error / off - 1.0) < 1e-9);
  CHECK((-r.least_m_n >= most && -r.least_m_n <= all));
}

// Claim: a table whose modes alone give far more at rest than it says the whole board does is refused, since
// one of the two must be wrong; short of that the board is made, and the report says how far off it is.
// Method: the board of the last case, which is all in its modes, with a share of its compliance: nothing, a
// millionth, 0.45 (the modes then give 2.2 times as much) and 0.6 (1.7 times).
TEST_CASE("full board: a give at rest that cannot be its modes' own is refused", "[full_board]") {
  const Known k = random_board(60, 21600.0, 8);
  const std::size_t p = k.ports();
  for (const double share : {0.0, 1e-6, 0.45, 0.6}) {
    std::vector<double> c = k.compliance();
    for (double& x : c) x *= share;
    MadeTable t = k.table();
    t.numbers("port.compliance", p, p, c);
    Built b(t, 48000.0);
    INFO("with " << share << " of the give: " << b.board.report().static_error);
    CHECK(bdsm::FullBoard::invalid_table_field(b.table) == nullptr);
    CHECK(b.status == (share == 0.6 ? Status::ok : Status::invalid_argument));
    CHECK(b.board.ready() == (share == 0.6));
    if (share == 0.6) CHECK((b.board.report().static_error > 0.66 && b.board.report().static_error < 0.75));
  }
}

// ===========================================================================================================
// At resonance
// ===========================================================================================================

// Claim: at its own frequency a carried mode answers a port as strongly as the continuous mode does, and
// sounds as loud at a microphone. Method: a board of one mode, pushed at a port by a steady sine whose period
// is a whole number of samples (4.8 to 16 kHz), until it has settled; the answer, read over whole periods,
// over the continuous mode's. What the engine's step makes of that ratio is known in closed form, since the
// mode's poles are the continuous mode's, exactly (mode_design.hpp). With f its damped frequency, sigma its
// decay, x = pi f T and a = tanh(sigma T / 2):
//
//   at a port        R = (sigma T / 2) (1 + a^2) / a  (1 - i sigma T / (4 x)) / (1 - i a cot(2 x))
//   the velocity's   the same R
//   part at a mic
//   the acceler-     R sqrt((1 + a^2 tan^2 x) / (1 + a^2))
//   ation's
//
// For a mode of the piano's board R's size is 1 to a few a^2, 1e-5 at sigma = 150 1/s, and its phase late by
// a thousandth of a radian: a damped mode's answer peaks a little beside the frequency at which it rings, and
// the trapezoidal rule moves the two by unequal amounts. Without the factors g_n the port's answer would be
// 10% short at 4.8 kHz and 75% at 16 kHz. A mode that dies away twenty times as fast shows that each factor
// is the one meant, and not one that agrees with it where there is little loss. Efforts, mean flows and the
// microphones' pressure all belong to a step's midpoint. The board has nothing above its one mode, so there
// is no spring.
//
// The same for a mode above level_to_hz, which is exact at rest: a port hears it too weak by the closed form
// (omega^2 + sigma^2) / Omega^2 (1 + (T Omega / 2)^2), Omega the size of the poles' place in the trapezoidal
// rule's plane, without loss (x / sin x)^2; the microphones hear it as they hear the other.
TEST_CASE("full board: a mode has its own level at its resonance, at the port and at the microphone",
          "[full_board]") {
  constexpr double kFs = 48000.0;
  const int period = GENERATE(3, 4, 6, 10);
  const double sigma = GENERATE(150.0, 3000.0);
  const bool level = GENERATE(true, false);
  const double f = kFs / period;
  Known k = random_board(1, 1000.0, 3);
  k.freq_hz = {std::hypot(f, sigma / (2.0 * kPi))};  // without its loss; with it the mode swings at f
  k.decay_per_s = {sigma};
  // At the first microphone the velocity counts as much as the acceleration, at the second it is alone.
  k.mic_accel[0] = {1.0 / (2.0 * kPi * f)};
  k.mic_accel[1] = {0.0};
  Built b(k.table(), kFs, level ? bdsm::FullBoard::kEveryMode : 1000.0);
  REQUIRE(b.status == Status::ok);
  REQUIRE(b.board.report().spring == 0);

  constexpr int kPort = 7, kOther = 2;
  const double w = 2.0 * kPi * f, T = 1.0 / kFs;
  std::vector<double> push(k.ports(), 0.0);
  Complex flow = 0.0, heard[2] = {};
  const int settle = period * (9000 / period), read = period * 200;  // exp(-150 / s x 9000 T) is 6e-13
  for (int i = 0; i < settle + read; ++i) {
    const double at = w * T * (i % period + 0.5);  // the step's midpoint
    push[kPort] = std::cos(at);
    b.bridge.board().free_pass(push.data());
    b.bridge.board().apply(nullptr);
    double p[2];
    b.bridge.radiate(p);
    if (i < settle) continue;
    const Complex turn = std::polar(2.0 / read, -at);
    flow += turn * 0.5 * (b.bank().flow_now(kOther) + b.bank().flow_end(kOther));
    for (std::size_t m = 0; m < 2; ++m) heard[m] += turn * p[m];
  }
  // The continuous mode, which swings at f: its velocity for a push of 1 N.
  const Complex v =
      k.weight[kPort][0] * Complex(0.0, w) / (k.mass_kg[0] * Complex(sigma * sigma, 2.0 * sigma * w));
  const double x = kPi / period, a = std::tanh(0.5 * sigma * T), tan_x = std::tan(x);
  const Complex R = 0.5 * sigma * T * (1.0 + a * a) / a * Complex(1.0, -0.25 * sigma * T / x) /
                    Complex(1.0, -a / std::tan(2.0 * x));
  const double accel = std::sqrt((1.0 + a * a * tan_x * tan_x) / (1.0 + a * a));
  INFO(f << " Hz, " << sigma << " 1/s: size " << std::abs(R) << ", phase " << std::arg(R));
  if (sigma == 150.0) CHECK((std::fabs(std::abs(R) - 1.0) < 1e-5 && std::fabs(std::arg(R)) < 2e-3));
  // The poles' place in the trapezoidal rule's plane, and what a mode exact at rest is short of at a port.
  const Complex z = std::exp(Complex(-sigma, w) * T), pole = 2.0 / T * (z - 1.0) / (z + 1.0);
  const double Omega2 = std::norm(pole);
  const double shorter = level ? 1.0 : (w * w + sigma * sigma) / Omega2 * (1.0 + 0.25 * T * T * Omega2);
  if (!level && sigma == 150.0) CHECK(std::fabs(shorter / std::pow(x / std::sin(x), 2) - 1.0) < 1e-4);
  CHECK(std::abs(flow * shorter / (k.weight[kOther][0] * v * R) - 1.0) < 1e-9);
  for (std::size_t m = 0; m < 2; ++m) {
    const Complex want = (Complex(0.0, w) * k.mic_accel[m][0] * accel + k.mic_vel[m][0]) * v * R;
    INFO("microphone " << m << ": " << std::abs(heard[m] / want - 1.0));
    CHECK(std::abs(heard[m] / want - 1.0) < 1e-9);
  }
}

// ===========================================================================================================
// The bookkeeping
// ===========================================================================================================

// Claim: every string's two rows are where TwoAxisBridge looks for them, the vertical one at its number and
// the horizontal one S further, a key finds its strings by number, from the bass side, and the microphones
// stand where the table has them. Unless init() is told otherwise, the modes below the strings' last partial
// are at their level at resonance, those above it exact at rest. Method: the description against the table,
// mode by mode, through the known factor; a key with one string, one with two and one with three.
TEST_CASE("full board: strings, rows and keys", "[full_board]") {
  const Known k = random_board(50, 21000.0, 11);
  Built b(k.table(), 48000.0);
  REQUIRE(b.status == Status::ok);
  const bdsm::BoardDescription d = b.board.description();
  CHECK(d.segments == 6);
  CHECK(b.board.strings() == 6);
  CHECK((b.board.fs() == 48000.0 && d.fs_hz == 48000.0));
  REQUIRE(d.mics == 2);
  CHECK((b.board.mic_place_m(1)[0] == 1.0 && b.board.mic_place_m(1)[1] == 0.25));
  CHECK((b.board.mic_place_m(0)[0] == 0.0 && b.board.mic_place_m(0)[2] == 2.0));
  CHECK(bdsm::invalid_board_field(d, 48000.0) == nullptr);
  CHECK(bdsm::FullBoard::kStringsEndHz == bdsm::StringPhysics{}.max_freq_hz);
  const auto all = static_cast<std::size_t>(d.modes);
  int at_rest = 0;
  for (std::size_t n = 0; n < 50; ++n) {
    CHECK(std::fabs(std::hypot(d.freq_hz[n], d.decay_per_s[n] / (2.0 * kPi)) - k.freq_hz[n]) <
          1e-14 * k.freq_hz[n]);
    const double g = d.w_vertical[n] / k.weight[0][n];  // the mode's factor, from the first string's row
    if (k.freq_hz[n] < bdsm::FullBoard::kStringsEndHz) {
      CHECK((g > 1.0 && d.role[n] == ModeRole::plain));
    } else {
      CHECK((g == 1.0 && d.role[n] == ModeRole::quasistatic));
      ++at_rest;
    }
    for (std::size_t s = 0; s < 6; ++s) {
      CHECK(std::fabs(d.w_vertical[s * all + n] - g * k.weight[s][n]) <
            1e-14 * std::fabs(g * k.weight[s][n]) + 1e-15);
      CHECK(std::fabs(d.w_horizontal[s * all + n] - g * k.weight[6 + s][n]) <
            1e-14 * std::fabs(g * k.weight[6 + s][n]) + 1e-15);
    }
  }
  CHECK((at_rest > 5 && at_rest < 45));
  const auto string = [&](int note, int unison) { return b.board.string_of(note, unison); };
  CHECK((string(21, 0) == 0 && string(40, 0) == 1 && string(40, 1) == 2 && string(60, 2) == 5));
  CHECK((string(21, 1) == -1 && string(40, 2) == -1 && string(60, 3) == -1 && string(60, -1) == -1));
  CHECK((string(22, 0) == -1 && string(20, 0) == -1 && string(109, 0) == -1));
  CHECK(bdsm::board_segment_of_note(d, 60) == 3);
  // It is no simple board: there is no band above its modes for elements to stand for.
  bdsm::HighBandElement e[64];
  CHECK(bdsm::default_high_band(d, 48000.0, e) == 0);
}

// Claim: a table may hold a third row for every string, its motion along itself, which the engine does not
// take: the board is then the same, bit for bit, as from the table without it. Method: one board of twelve
// ports read as six strings with two directions, and the same with six rows more, whose give at rest goes
// along.
TEST_CASE("full board: the strings' own direction in the table changes nothing", "[full_board]") {
  const Known k = random_board(50, 21000.0, 11);
  Known three = k;
  const Known more = random_board(50, 21000.0, 12);
  for (std::size_t s = 0; s < k.strings(); ++s) three.weight.push_back(more.weight[s]);
  MadeTable t = k.table();
  std::vector<double> w, c(18 * 18);
  for (const std::vector<double>& row : three.weight) w.insert(w.end(), row.begin(), row.end());
  for (std::size_t a = 0; a < 18; ++a)
    for (std::size_t b = 0; b < 18; ++b)
      for (std::size_t n = 0; n < 50; ++n)
        c[a * 18 + b] += three.weight[a][n] * three.weight[b][n] / k.stiffness(n);
  const std::vector<double> two = k.compliance();  // the first twelve rows to the bit
  for (std::size_t a = 0; a < 12; ++a)
    for (std::size_t b = 0; b < 12; ++b) c[a * 18 + b] = two[a * 12 + b];
  t.numbers("port.weight", 18, 50, w);
  t.numbers("port.compliance", 18, 18, c);
  Built with(t, 48000.0), without(k.table(), 48000.0);
  REQUIRE((with.status == Status::ok && without.status == Status::ok));
  const bdsm::BoardDescription d = with.board.description(), e = without.board.description();
  REQUIRE((d.modes == e.modes && d.segments == 6));
  const auto same = [](std::span<const double> x, std::span<const double> y) {
    return x.size() == y.size() && std::memcmp(x.data(), y.data(), x.size_bytes()) == 0;
  };
  CHECK((same(d.freq_hz, e.freq_hz) && same(d.decay_per_s, e.decay_per_s) && same(d.mass_kg, e.mass_kg)));
  CHECK((same(d.w_vertical, e.w_vertical) && same(d.w_horizontal, e.w_horizontal)));
  CHECK((same(d.mic_accel, e.mic_accel) && same(d.mic_vel, e.mic_vel)));
}

// Claim: a mode that the table itself wants exact at rest is stepped so, whatever its frequency, and pushed
// and heard with the table's own numbers; its neighbors are as they were. Method: one mode at about 8 kHz
// given that role, the description against that of the same table without it.
TEST_CASE("full board: a mode that the table wants exact at rest", "[full_board]") {
  const Known k = random_board(50, 21000.0, 11);
  const auto at = static_cast<std::size_t>(std::lower_bound(k.freq_hz.begin(), k.freq_hz.end(), 8000.0) -
                                           k.freq_hz.begin());
  MadeTable t = k.table();
  std::vector<std::uint8_t> role(50, 0);
  role[at] = 1;
  t.bytes("mode.role", role);
  Built b(t, 48000.0), plain(k.table(), 48000.0);
  REQUIRE((b.status == Status::ok && plain.status == Status::ok));
  const bdsm::BoardDescription d = b.board.description(), was = plain.board.description();
  const auto all = static_cast<std::size_t>(d.modes), before = static_cast<std::size_t>(was.modes);
  CHECK((d.role[at] == ModeRole::quasistatic && was.role[at] == ModeRole::plain));
  for (std::size_t n = 0; n < 50; ++n) {
    const bool it = n == at;
    CHECK((it || d.role[n] == was.role[n]));
    for (std::size_t s = 0; s < 6; ++s) {
      CHECK(d.w_vertical[s * all + n] == (it ? k.weight[s][n] : was.w_vertical[s * before + n]));
      CHECK(d.w_horizontal[s * all + n] == (it ? k.weight[6 + s][n] : was.w_horizontal[s * before + n]));
    }
    for (std::size_t j = 0; j < 2; ++j) {
      CHECK(d.mic_accel[j * all + n] == (it ? k.mic_accel[j][n] : was.mic_accel[j * before + n]));
      CHECK(d.mic_vel[j * all + n] == (it ? k.mic_vel[j][n] : was.mic_vel[j * before + n]));
    }
  }
}

// Claim: a board made for one sample rate cannot be stepped at another, where its levels would be wrong by up
// to half without a sound of complaint. Method: a board for 44.1 kHz and a bridge at 48 kHz, where every mode
// of it would fit; and one that says nothing of a rate, which any takes.
TEST_CASE("full board: a board of one sample rate is refused at another", "[full_board]") {
  const Known k = random_board(20, 19000.0, 2);
  Built b(k.table(), 44100.0);
  REQUIRE(b.status == Status::ok);
  bdsm::BoardDescription d = b.board.description();
  bdsm::HeapArena arena(2 * bdsm::TwoAxisBridge<double>::required_bytes(d));
  bdsm::TwoAxisBridge<double> bridge;
  CHECK(bdsm::invalid_board_field(d, 44100.0) == nullptr);
  const char* const field = bdsm::invalid_board_field(d, 48000.0);
  REQUIRE(field != nullptr);
  CHECK(std::string(field) == "fs_hz");
  CHECK(bridge.init(arena, d, 48000.0) == Status::invalid_argument);
  d.fs_hz = 0.0;
  CHECK(bridge.init(arena, d, 48000.0) == Status::ok);
}

// Claim: a table that is not whole, or holds what no board can, is refused by the name of its array, and
// nothing is built. Method: every array missing, a row short, of another wrong size and with one wrong value,
// one at a time. Where an array is short that gives the others their size, the next one is named.
TEST_CASE("full board: a table that is no board's is refused by name", "[full_board]") {
  const Known k = random_board(20, 21000.0, 2);
  const MadeTable good = k.table();
  const std::size_t n = 20, ports = k.ports();
  const double nan = std::nan("");
  using Change = std::function<void(MadeTable&)>;
  const auto with = [&](std::vector<double> x, std::size_t at, double value) {
    x[at] = value;
    return x;
  };
  std::vector<double> weights;
  for (const std::vector<double>& r : k.weight) weights.insert(weights.end(), r.begin(), r.end());
  const std::vector<double> c = k.compliance(), mic(2 * n, 1.0);
  std::vector<std::pair<std::string, Change>> wrong;
  for (const char* name :
       {"mode.complete_to_hz", "mode.freq_hz", "mode.decay_per_s", "mode.mass_kg", "mode.role", "string.note",
        "string.unison", "port.weight", "port.compliance", "mic.acceleration", "mic.velocity", "mic.place_m"})
    wrong.emplace_back(name, [name](MadeTable& t) { t.drop(name); });
  for (const auto& [array, named] :
       std::vector<std::pair<const char*, const char*>>{{"mode.freq_hz", "mode.decay_per_s"},
                                                        {"mode.decay_per_s", "mode.decay_per_s"},
                                                        {"mode.mass_kg", "mode.mass_kg"},
                                                        {"mode.role", "mode.role"},
                                                        {"string.note", "string.unison"},
                                                        {"string.unison", "string.unison"},
                                                        {"port.weight", "port.weight"},
                                                        {"port.compliance", "port.compliance"},
                                                        {"mic.acceleration", "mic.velocity"},
                                                        {"mic.velocity", "mic.velocity"},
                                                        {"mic.place_m", "mic.place_m"}})
    wrong.emplace_back(named, [it = std::string(array)](MadeTable& t) { t.shorten(it); });
  const auto add = [&](const char* name, std::size_t rows, std::size_t cols, const std::vector<double>& x) {
    wrong.emplace_back(name, [=](MadeTable& t) { t.numbers(name, rows, cols, x); });
  };
  const auto add_bytes = [&](const char* name, const std::vector<std::uint8_t>& x) {
    wrong.emplace_back(name, [=](MadeTable& t) { t.bytes(name, x); });
  };
  add("mode.complete_to_hz", 1, 1, {0.0});
  add("mode.freq_hz", n, 1, with(k.freq_hz, 3, 1.0));  // not ascending
  add("mode.freq_hz", n, 1, with(k.freq_hz, 0, 0.0));
  add("mode.freq_hz", n, 1, with(k.freq_hz, n - 1, nan));
  add("mode.decay_per_s", n, 1, with(k.decay_per_s, 4, -1.0));
  add("mode.decay_per_s", n, 1,
      with(k.decay_per_s, 4, 2.0 * kPi * k.freq_hz[4]));  // a mode that never swings
  wrong.emplace_back("mode.decay_per_s",
                     [&](MadeTable& t) {  // below 2 pi f by a bit, and yet it stands still
                       t.numbers("mode.freq_hz", n, 1, with(k.freq_hz, 0, 320.1));
                       t.numbers("mode.decay_per_s", n, 1, with(k.decay_per_s, 0, 2011.2476168281855));
                     });
  add("mode.mass_kg", n, 1, with(k.mass_kg, 5, 0.0));
  std::vector<std::uint8_t> role(n, 0);
  role[7] = 9;
  add_bytes("mode.role", role);
  add_bytes("string.note", {21, 40, 40, 60, 60, 109});
  add_bytes("string.note", {21, 60, 60, 40, 40, 40});
  add_bytes("string.unison", {0, 0, 0, 0, 1, 2});
  add_bytes("string.unison", {0, 0, 1, 1, 2, 3});
  add("port.weight", ports, n, with(weights, ports * n - 1, nan));
  add("port.weight", n, ports, weights);
  add("port.compliance", ports, ports, with(c, 1, c[1] * 1.5));  // not symmetric
  add("port.compliance", ports, ports, with(c, 0, -c[0]));
  add("mic.acceleration", 2, n, with(mic, 3, nan));
  add("mic.acceleration", 5, n, std::vector<double>(5 * n, 1.0));  // more microphones than a board takes
  add("mic.velocity", 2, n, with(mic, n + 1, nan));
  add("mic.place_m", 2, 3, with(std::vector<double>(6, 1.0), 5, nan));
  add("mic.place_m", 3, 3, std::vector<double>(9, 1.0));
  for (const auto& [name, change] : wrong) {
    INFO(name);
    MadeTable t = good;
    change(t);
    Built b(t, 48000.0);
    CHECK(b.status == Status::invalid_argument);
    CHECK_FALSE(b.board.ready());
    CHECK(b.board.description().modes == 0);
    CHECK(bdsm::FullBoard::required_bytes(b.table, 48000.0) == 0);
    const char* field = bdsm::FullBoard::invalid_table_field(b.table);
    REQUIRE(field != nullptr);
    CHECK(std::string(field) == name);
  }
  // Whole, but not for this rate. A table up to 21.6 kHz serves every rate there is, and one that ends a
  // little lower only those whose 0.45 it reaches: 47.7 kHz, but not 48, nor anything above.
  MadeTable lower = good;
  lower.numbers("mode.complete_to_hz", 1, 1, {21500.0});
  for (const double fs : {44100.0, 47700.0, 48000.0, 48001.0, 96000.0, 192000.0, 0.0, -48000.0, nan}) {
    for (const bool whole : {true, false}) {
      INFO("at " << fs << " Hz, up to " << (whole ? 21600 : 21500));
      const Built at(whole ? good : lower, fs);
      const bool serves = fs > 0.0 && (whole || fs < 47750.0);
      CHECK(bdsm::FullBoard::reaches(at.table, fs) == serves);
      CHECK(at.status == (serves ? Status::ok : Status::invalid_argument));
    }
  }
  // A rate at which not one mode fits, and a level that is no number.
  Built none(good, 100.0);
  CHECK((none.status == Status::invalid_argument && bdsm::FullBoard::required_bytes(none.table, 100.0) == 0));
  CHECK(Built(good, 48000.0, nan).status == Status::invalid_argument);
  // An arena a little too small.
  Built b(good, 48000.0);
  bdsm::HeapArena small(bdsm::FullBoard::required_bytes(b.table, 48000.0) / 2);
  bdsm::FullBoard board;
  CHECK(board.init(small, b.table, 48000.0) == Status::out_of_memory);
  CHECK_FALSE(board.ready());
}
