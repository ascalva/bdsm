// -- Tests / MicLow: how a microphone hears the board as far up as the air is solved for --------------------
// OBJECT:    output/mic_low.hpp: the responses of a grid for a place, from a file with sources, channels and
//            what they drive.
// INVARIANT: the responses are the transform of mic_low.hpp's formula, worked out here in double at thousands
//            of frequencies, so finely that nothing comes round.
// ENFORCED:  ctest, from this file.
// SEE:       mic_files_fixture.hpp (the made-up air); test_mic_band.cpp (above 1.7 kHz).
//
// The reference. For one newton in pattern q the microphone hears T_q(f) = K(f) (sum_m g_mq R_m(f) V_m +
// rest_q), summed over the channels, with K what the sources give it. K comes from the field of a point
// source by taking differences over a tenth of a millimeter, as the definition of a dipole and of a gradient
// says. The response at time t is then the integral of T e^(2 pi i f t) over f, a sum in steps of a tenth of
// a hertz: it repeats only after 10 s, when every mode is silent.

#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/mic_low.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "mic_files_fixture.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::ModeTable;
using bdsm::Status;
using bdsm::output::MicLow;
using bdsm::output::MicModes;
using bdsm::output::MicPulls;
using bdsm::output::MicShot;
using bdsm::output::Vec3;
using mic_fixture::MadeGrid;
using mic_fixture::MadeModes;
using Complex = std::complex<double>;

constexpr double kPi = 3.14159265358979323846, kSound = 343.0;

/// A place and what the builder works out for it before the grids begin. The first sound comes from 0.6 m.
MicShot shot_at(Vec3 place, Vec3 aim, double pressure, double motion) {
  MicShot s;
  s.place = place, s.aim = (1.0 / length(aim)) * aim;
  s.pressure = pressure, s.motion = motion;
  s.first_s = 0.6 / kSound, s.straight_m = 0.7;
  s.sound_m_s = kSound;
  return s;
}

/// What a unit point source at c gives at x, and its mirror image under the floor: e^(-(mu + i k) R) / (4 pi
/// R), the loss counted beyond the straight way, the time from the first sound on.
Complex point(Vec3 x, Vec3 c, double hz, const MicShot& shot, double loss) {
  const double r = length(x - c);
  return std::exp(-loss * (r - shot.straight_m)) / (4.0 * kPi * r) *
         std::polar(1.0, -2.0 * kPi * hz * (r / kSound - shot.first_s));
}

/// K for each source: what the microphone hears of a dipole that points along n, and of its image.
std::vector<Complex> sources(const MadeGrid& grid, const MicShot& shot, double hz) {
  constexpr double kSmall = 1e-4;  // [m]
  std::vector<Complex> out;
  for (int s = 0; s < grid.sources; ++s) {
    const double* const q = &grid.source[static_cast<std::size_t>(6 * s)];
    const Vec3 c{q[0], q[1], q[2]}, n{q[3], q[4], q[5]}, low{q[0], q[1], 2.0 * grid.floor_m - q[2]},
        turned{q[3], q[4], -q[5]};
    const auto dipole = [&](Vec3 x) {
      const auto slope = [&](Vec3 at, Vec3 along) {
        return (point(x, at + kSmall * along, hz, shot, grid.loss_per_m) -
                point(x, at - kSmall * along, hz, shot, grid.loss_per_m)) /
               (2.0 * kSmall);
      };
      return slope(c, n) + slope(low, turned);
    };
    const Complex p = dipole(shot.place);
    const Complex gradient =
        (dipole(shot.place + kSmall * shot.aim) - dipole(shot.place - kSmall * shot.aim)) / (2.0 * kSmall);
    // the air's motion times rho c is (i / k) grad p
    out.push_back(shot.pressure * p - shot.motion * Complex(0.0, kSound / (2.0 * kPi * hz)) * gradient);
  }
  return out;
}

/// T_q(f) for all patterns, without the share.
std::vector<Complex> heard(const MadeGrid& grid, const MadeModes& modes, const MicShot& shot, double hz) {
  const std::vector<Complex> k = sources(grid, shot, hz);
  std::vector<Complex> out(static_cast<std::size_t>(grid.patterns));
  for (int c = 0; c < grid.channels; ++c) {
    Complex a = 0.0;
    for (int s = 0; s < grid.sources; ++s)
      a += grid.strength[static_cast<std::size_t>(c * grid.sources + s)] * k[static_cast<std::size_t>(s)];
    for (int q = 0; q < grid.patterns; ++q) {
      Complex all = grid.stiff(hz) * grid.rest[static_cast<std::size_t>(q * grid.channels + c)];
      for (int m = 0; m < grid.modes; ++m)
        all += modes.move(grid.first_mode + m, q) * modes.response(grid.first_mode + m, hz) *
               grid.drive[static_cast<std::size_t>(m * grid.channels + c)];
      out[static_cast<std::size_t>(q)] += a * all;
    }
  }
  return out;
}

/// The responses at the samples `when` (counted from the first sound), [when][pattern], by the reference.
std::vector<std::vector<double>> reference(const MadeGrid& grid, const MadeModes& modes, const MicShot& shot,
                                           const std::vector<int>& when) {
  constexpr double kStep = 0.1;  // [Hz]
  std::vector<std::vector<double>> out(when.size(),
                                       std::vector<double>(static_cast<std::size_t>(grid.patterns)));
  for (double hz = grid.edge_hz[0] + 0.5 * kStep; hz < grid.edge_hz[3]; hz += kStep) {
    const double share = grid.share(hz);
    const std::vector<Complex> t = heard(grid, modes, shot, hz);
    for (std::size_t i = 0; i < when.size(); ++i) {
      const Complex turn = 2.0 * kStep / bdsm::output::kMicRate * share *
                           std::polar(1.0, 2.0 * kPi * hz * when[i] / bdsm::output::kMicRate);
      for (std::size_t q = 0; q < t.size(); ++q) out[i][q] += (t[q] * turn).real();
    }
  }
  return out;
}

/// A grid made from files, and room for one thread. `along`: how the modes move the patterns along the
/// strings, if there are any; `pulls`: whether the grid is asked for these.
struct Made {
  Made(const MadeGrid& known, const MadeModes& known_modes, int samples, const MadeModes* along = nullptr,
       MicPulls pulls = MicPulls::two) {
    bdsmtest::MadeTable b, a;
    known_modes.put(b), known.put(a);
    if (along != nullptr) along->put_moves(b, "mode.along");
    board = b.file(), air = a.file();
    REQUIRE(board_table.open(board) == Status::ok);
    REQUIRE(air_table.open(air) == Status::ok);
    const MicModes modes(board_table, pulls);
    REQUIRE(modes.missing() == nullptr);
    const char* const missing = MicLow::missing(air_table, modes, known.number);
    REQUIRE((missing == nullptr ? std::string() : std::string(missing)) == "");
    const std::size_t bytes = MicLow::required_bytes(air_table, modes, known.number, samples);
    memory.emplace_back(bytes);
    REQUIRE(low.init(memory.back(), air_table, modes, known.number, samples) == Status::ok);
    REQUIRE(memory.back().used() == bytes);
  }
  /// All pieces one after the other, or in the order that `order` makes of 0 .. n - 1, in a scratch space
  /// full of bytes that are no numbers.
  void run(const MicShot& shot, const std::function<int(int, int)>& order = {}) {
    memory.emplace_back(low.scratch());
    std::byte* const scratch = memory.back().alloc<std::byte>(low.scratch()).data();
    const auto phase = [&](int pieces, auto&& piece) {
      for (int i = 0; i < pieces; ++i) {
        std::fill(scratch, scratch + low.scratch(), std::byte{0xff});
        piece(order ? order(i, pieces) : i);
      }
    };
    phase(low.hears(), [&](int i) { low.hear(i, shot, 0, scratch); });
    phase(low.rings(), [&](int i) { low.ring(i, scratch); });
    phase(low.joins(), [&](int i) { low.join(i); });
  }
  /// The responses at sample t, those along the strings behind the others.
  [[nodiscard]] std::vector<float> at(int t) const {
    std::vector<float> out(static_cast<std::size_t>(8 * low.groups()), 0.0F);
    low.add(t, out.data(), low.groups() > low.others() ? out.data() + 8 * low.others() : nullptr);
    return out;
  }
  std::vector<std::byte> board, air;
  ModeTable board_table, air_table;
  std::deque<HeapArena> memory;
  MicLow low;
};

/// The largest number that the reference has.
double largest(const std::vector<std::vector<double>>& right) {
  double most = 0.0;
  for (const auto& row : right)
    for (const double x : row) most = std::max(most, std::abs(x));
  return most;
}

/// How far the grid's responses are off at the samples `when`, against the largest that the reference has.
double off(const Made& m, const MadeGrid& grid, const MadeModes& modes, const MicShot& shot,
           const std::vector<int>& when) {
  const auto right = reference(grid, modes, shot, when);
  double wrong = 0.0;
  for (std::size_t i = 0; i < when.size(); ++i) {
    const std::vector<float> is = m.at(when[i]);
    for (std::size_t q = 0; q < is.size(); ++q)
      wrong = std::max(wrong, std::abs(static_cast<double>(is[q]) - right[i][q]));
  }
  return wrong / largest(right);
}

/// Every so many samples from `from` to `to`.
std::vector<int> every(int step, int from, int to) {
  std::vector<int> out;
  for (int t = from; t < to; t += step) out.push_back(t);
  return out;
}

}  // namespace

// Without modes only the air is left: a click that passes. For a pressure microphone, one that hears motion
// alone, and a cardioid. Measured: 0.014 % off in the fine grid, 0.007 % in the wide one (25 December 2026).
TEST_CASE("a source is a dipole and its mirror image", "[mic_low]") {
  for (const int number : {0, 1})
    for (const auto& [pressure, motion] : {std::pair{1.0, 0.0}, {0.0, 1.0}, {0.5, 0.5}}) {
      CAPTURE(number, pressure, motion);
      const MadeModes modes({100.0}, {5.0}, 16, 31);
      MadeGrid grid(number, modes, 0, 1, 11, 3, 32);
      std::fill(grid.drive.begin(), grid.drive.end(), Complex(0.0));
      const MicShot shot = shot_at({1.3, 2.3, 0.7}, {-0.2, -1.0, -0.4}, pressure, motion);
      Made m(grid, modes, 2000);
      m.run(shot);
      CHECK(off(m, grid, modes, shot, every(67, -8, 1500)) < 5e-4);
    }
}

// The high grid steps no modes. Its window ends 60 ms, 2,880 samples, after the first sound; behind it there
// is nothing. Measured: 0.005 % off (26 December 2026).
TEST_CASE("a grid without modes", "[mic_low]") {
  const MadeModes modes({100.0}, {5.0}, 16, 41);
  const MadeGrid grid(2, modes, 0, 0, 11, 6, 42);
  REQUIRE(grid.first == 121);
  REQUIRE(grid.frequencies == 255);
  for (const auto& [pressure, motion] : {std::pair{1.0, 0.0}, {0.5, 0.5}}) {
    CAPTURE(pressure);
    const MicShot shot = shot_at({1.3, 2.3, 0.7}, {-0.2, -1.0, -0.4}, pressure, motion);
    Made m(grid, modes, 4000);
    CHECK(m.low.joins() == 0);
    m.run(shot);
    CHECK(off(m, grid, modes, shot, every(41, -8, 2700)) < 5e-4);
    std::vector<Complex> a(1, 0.0);
    m.low.ringing(a.data());
    CHECK(a[0] == Complex(0.0));
    for (const int t : {2950, 3400, 3999})
      for (const float x : m.at(t)) CHECK(x == 0.0F);
  }
  // Responses that end before the window does are the same ones.
  Made whole(grid, modes, 4000), brief(grid, modes, 300);
  const MicShot shot = shot_at({0.4, 1.0, 0.6}, {0.0, 0.0, -1.0}, 0.5, 0.5);
  whole.run(shot), brief.run(shot);
  for (int t = -8; t < 300; t += 7) CHECK(whole.at(t) == brief.at(t));
}

// A grid that the file has not: nothing to do, and nothing added.
TEST_CASE("a grid that is not there", "[mic_low]") {
  const MadeModes modes({150.0, 300.0}, {5.0, 6.0}, 16, 43);
  bdsmtest::MadeTable a;
  MadeGrid(1, modes, 0, 2, 5, 3, 44).put(a);
  const std::vector<std::byte> air = a.file();
  ModeTable table;
  REQUIRE(table.open(air) == Status::ok);
  CHECK(MicLow::there(table, 1));
  CHECK_FALSE(MicLow::there(table, 2));
  const MicLow none;
  CHECK((none.hears() == 0 && none.rings() == 0 && none.joins() == 0 && none.frequencies() == 0));
  std::vector<float> row(16, 3.0F);
  none.add(5, row.data());
  CHECK(row == std::vector<float>(16, 3.0F));
  std::vector<Complex> ringing(2, 7.0);
  none.ringing(ringing.data());
  CHECK(ringing == std::vector<Complex>(2, 7.0));
}

// Modes that ring for many times the window's length: at 140 ms after the first sound (fine grid) or 60 ms
// (wide grid) the drive is over, and what is left is their own ringing, to the end of the responses and
// beyond: there it is A e^(s t) + its conjugate for each mode, with the A that ringing() gives.
//
// What is off is not the ringing but its drive. The edge between the grids is 100 Hz wide and rings before
// the first sound for longer than the 20 ms that the window has there. What is cut off weighs little against
// the sound at 550 Hz, where it belongs, but more against a mode at 41 Hz: such a mode moves easily at 550
// Hz, and so its drive there is a hundred times what makes it ring. Measured against the loudest sample: 0.5
// % in the fine grid, 0.01 % in the wide one, whose lowest mode lies at 420 Hz (25 December 2026).
TEST_CASE("a mode rings as its equation says", "[mic_low]") {
  for (const int number : {0, 1}) {
    CAPTURE(number);
    std::vector<double> hz, decay;
    for (int m = 0; m < 11; ++m) {  // from 41 to 560 Hz, or from 420 to 2,020
      hz.push_back((number == 0 ? 41.0 : 420.0) + (number == 0 ? 52.0 : 160.0) * m);
      decay.push_back(hz.back() * kPi * (m % 2 == 0 ? 0.02 : 0.008));  // loss factors of 2 and 0.8 %
    }
    const MadeModes modes(hz, decay, 24, 33);
    const MadeGrid grid(number, modes, 0, 11, 9, 5, 34);
    const MicShot shot = shot_at({0.8, 0.7, 0.9}, {0.0, 0.0, -1.0}, 0.5, 0.5);
    const double limit = number == 0 ? 7e-3 : 4e-4;
    Made m(grid, modes, 9000);
    m.run(shot);
    const std::vector<int> early = every(211, -8, 9000), late = every(197, 9000, 12000);
    CHECK(off(m, grid, modes, shot, early) < limit);

    std::vector<Complex> a(static_cast<std::size_t>(modes.modes()), 0.0);
    m.low.ringing(a.data());
    const auto right = reference(grid, modes, shot, late);
    double wrong = 0.0;
    for (std::size_t i = 0; i < late.size(); ++i)
      for (int q = 0; q < grid.patterns; ++q) {
        double is = 0.0;
        for (int n = 0; n < modes.modes(); ++n) {
          const Complex pole(-modes.decay_per_s[static_cast<std::size_t>(n)],
                             modes.angular_per_s[static_cast<std::size_t>(n)]);
          is += 2.0 * modes.move(n, q) *
                (a[static_cast<std::size_t>(n)] * std::exp(pole * (late[i] / bdsm::output::kMicRate))).real();
        }
        wrong = std::max(wrong, std::abs(is - right[i][static_cast<std::size_t>(q)]));
      }
    CHECK(wrong / largest(reference(grid, modes, shot, early)) < limit);
  }
}

// A grid that steps only some of the board's modes leaves the others alone, and a real microphone's two
// curves do what an ideal kind's two shares do when they are flat. Measured: 0.1 % off, by the edge between
// the grids again (25 December 2026).
TEST_CASE("the grid's own modes, and two curves", "[mic_low]") {
  const MadeModes modes({60.0, 120.0, 180.0, 260.0, 330.0, 420.0, 470.0, 520.0, 610.0, 700.0},
                        std::vector<double>(10, 6.0), 16, 35);
  const MadeGrid grid(0, modes, 2, 5, 9, 4, 36);
  MicShot shot = shot_at({2.4, 0.4, 0.3}, {-1.0, 0.1, 0.0}, 0.7, 0.3);
  Made m(grid, modes, 4000);
  m.run(shot);
  CHECK(off(m, grid, modes, shot, every(53, -8, 4000)) < 3e-3);
  std::vector<Complex> a(10, 0.0);
  m.low.ringing(a.data());
  for (std::size_t n = 0; n < 10; ++n) CHECK((std::abs(a[n]) > 0.0) == (n >= 2 && n < 7));

  std::vector<float> curves;
  for (int f = 0; f < grid.frequencies; ++f) curves.insert(curves.end(), {0.7F, 0.0F, 0.3F, 0.0F});
  const std::vector<float> before = m.at(700);
  shot.curves = curves.data(), shot.pressure = shot.motion = 9.0;
  m.run(shot);
  for (std::size_t q = 0; q < before.size(); ++q) CHECK(m.at(700)[q] == before[q]);
}

// Each piece writes to places of its own, and nothing of the place before is left: the same bits.
TEST_CASE("pieces of a grid in any order", "[mic_low]") {
  const MadeModes modes({150.0, 300.0, 600.0, 900.0, 1200.0, 1500.0, 1800.0, 1900.0, 2000.0},
                        std::vector<double>(9, 9.0), 16, 37);
  const MadeGrid grid(1, modes, 1, 8, 20, 9, 38);
  const MicShot shot = shot_at({0.4, 1.0, 0.6}, {0.0, 0.0, -1.0}, 0.5, 0.5);
  Made one(grid, modes, 5000), other(grid, modes, 5000);
  one.run(shot);
  other.run(shot_at({1.9, 0.2, -0.5}, {0.0, 1.0, 0.0}, 1.0, 0.0));  // another place first
  other.run(shot, [](int i, int n) { return n - 1 - i; });
  bool same = true;
  for (int t = -8; t < 5000; t += 3) same = same && one.at(t) == other.at(t);
  CHECK(same);
}

// Two kinds of patterns in one file. Where the grid steps modes both hear the same channels; where it steps
// none those along the strings have channels of their own. Each kind has to sound as if it were alone, to the
// bit, and a grid that is asked for the first one only must not know of the other.
TEST_CASE("two kinds of patterns on a grid", "[mic_low]") {
  const std::vector<double> hz{70.0, 150.0, 260.0, 420.0, 700.0, 900.0, 1100.0, 1300.0, 1500.0},
      decay(9, 8.0);
  const MadeModes modes(hz, decay, 24, 45), along(hz, decay, 16, 46);
  for (const int number : {0, 1, 2}) {
    CAPTURE(number);
    MadeGrid grid(number, modes, number, number == 2 ? 0 : 6, 21, 7, 47);
    grid.add_along(16, number == 2 ? 12 : 0, 48);
    constexpr int kSamples = 4000;
    Made both(grid, modes, kSamples, &along, MicPulls::three), first(grid, modes, kSamples, &along);
    Made alone(grid, modes, kSamples), second(grid.only_along(), along, kSamples);
    REQUIRE((both.low.others() == 3 && both.low.groups() == 5));
    REQUIRE((first.low.others() == 3 && first.low.groups() == 3));
    const MicShot shot = shot_at({0.5, 0.9, 0.7}, {0.3, -0.2, -1.0}, 0.4, 0.6);
    for (Made* const m : {&both, &first, &alone, &second}) m->run(shot);
    bool same = true, sounds = false;
    for (int t = -8; t < kSamples; t += 7) {
      std::vector<float> right = alone.at(t);
      same = same && first.at(t) == right;
      const std::vector<float> theirs = second.at(t);
      right.insert(right.end(), theirs.begin(), theirs.end());
      same = same && both.at(t) == right;
      for (const float x : theirs) sounds = sounds || x != 0.0F;
    }
    CHECK(same);
    CHECK(sounds);
    // What the modes ring with in the end does not depend on whom they move.
    std::vector<Complex> a(9, 0.0), b(9, 0.0);
    both.low.ringing(a.data()), alone.low.ringing(b.data());
    CHECK(a == b);
  }
}

// The arrays for the pulls along the strings, when these are asked for; else nobody looks at them.
TEST_CASE("patterns along the strings that do not fit are refused", "[mic_low]") {
  const MadeModes known_modes({150.0, 300.0}, {5.0, 6.0}, 16, 49), along({150.0, 300.0}, {5.0, 6.0}, 8, 50);
  using Spoil = std::function<void(bdsmtest::MadeTable&)>;
  // The first thing amiss in the files of a grid whose patterns along the strings have channels of their own,
  // or share its own.
  const auto refused = [&](bool own, const Spoil& air_spoil, const Spoil& board_spoil) -> std::string {
    const int number = own ? 2 : 1;
    MadeGrid known(number, known_modes, 0, own ? 0 : 2, 5, 3, 51);
    known.add_along(8, own ? 4 : 0, 52);
    bdsmtest::MadeTable b, a;
    known_modes.put(b), along.put_moves(b, "mode.along"), known.put(a);
    if (air_spoil) air_spoil(a);
    if (board_spoil) board_spoil(b);
    const std::vector<std::byte> board = b.file(), air = a.file();
    ModeTable board_table, air_table;
    REQUIRE(board_table.open(board) == Status::ok);
    REQUIRE(air_table.open(air) == Status::ok);
    const MicModes modes(board_table, MicPulls::three), two(board_table);
    CHECK((two.missing() == nullptr && MicLow::missing(air_table, two, number) == nullptr));
    const char* name = modes.missing();
    if (name == nullptr) name = MicLow::missing(air_table, modes, number);
    if (name == nullptr) return "";
    HeapArena memory(1 << 20);
    MicLow low;
    CHECK(low.init(memory, air_table, modes, number, 1000) == Status::invalid_argument);
    return name;
  };
  CHECK(refused(false, {}, {}).empty());
  CHECK(refused(true, {}, {}).empty());
  CHECK(refused(false, {}, [](bdsmtest::MadeTable& t) { t.drop("mode.along"); }) == "mode.along");
  CHECK(refused(false, {}, [](bdsmtest::MadeTable& t) { t.shorten("mode.along"); }) == "mode.along");
  const double none = std::numeric_limits<double>::quiet_NaN();
  CHECK(refused(false, {}, [&](bdsmtest::MadeTable& t) { t.spoil("mode.along", none); }) == "mode.along");
  for (const std::string name : {"along_rest", "along_rest_step"}) {
    CAPTURE(name);
    CHECK(refused(false, [&](bdsmtest::MadeTable& t) { t.drop("air1." + name); }, {}) == name);
    CHECK(refused(true, [&](bdsmtest::MadeTable& t) { t.shorten("air2." + name); }, {}) == name);
  }
  CHECK(refused(false, [&](bdsmtest::MadeTable& t) { t.spoil("air1.along_rest_step", none); }, {}) ==
        "along_rest_step");
  // Channels of their own: how many, and what the sources give them. One without the others is refused too.
  for (const std::string name : {"along_channels", "along_strength", "along_strength_step"}) {
    CAPTURE(name);
    CHECK(refused(true, [&](bdsmtest::MadeTable& t) { t.shorten("air2." + name); }, {}) == name);
    CHECK(refused(true, [&](bdsmtest::MadeTable& t) { t.drop("air2." + name); }, {}) != "");
  }
}

// Every array is taken away and shortened once, and a few numbers are made such as no file has: missing()
// names the array, and init() refuses.
TEST_CASE("an air's file that does not fit is refused", "[mic_low]") {
  const MadeModes known_modes({150.0, 300.0}, {5.0, 6.0}, 16, 39);
  const MadeGrid known(1, known_modes, 0, 2, 5, 3, 40);
  using Spoil = std::function<void(bdsmtest::MadeTable&)>;
  const auto refused = [&](const Spoil& air_spoil, const Spoil& board_spoil) -> std::string {
    bdsmtest::MadeTable b, a;
    known_modes.put(b), known.put(a);
    if (air_spoil) air_spoil(a);
    if (board_spoil) board_spoil(b);
    const std::vector<std::byte> board = b.file(), air = a.file();
    ModeTable board_table, air_table;
    REQUIRE(board_table.open(board) == Status::ok);
    REQUIRE(air_table.open(air) == Status::ok);
    const MicModes modes(board_table);
    const char* name = modes.missing();
    if (name == nullptr) name = MicLow::missing(air_table, modes, 1);
    if (name == nullptr) return "";
    HeapArena memory(1 << 20);
    MicLow low;
    CHECK(low.init(memory, air_table, modes, 1, 1000) == Status::invalid_argument);
    return name;
  };
  CHECK(refused({}, {}).empty());
  for (const std::string name : {"step_hz", "frequency", "wave", "share", "modes", "set", "channels",
                                 "strength", "strength_step", "mode", "mode_step", "rest", "rest_step"}) {
    CAPTURE(name);
    CHECK(refused([&](bdsmtest::MadeTable& t) { t.drop("air1." + name); }, {}) == name);
    CHECK(refused([&](bdsmtest::MadeTable& t) { t.shorten("air1." + name); }, {}) != "");
  }
  CHECK(refused([](bdsmtest::MadeTable& t) { t.drop("source1"); }, {}) == "set");
  CHECK(refused([](bdsmtest::MadeTable& t) { t.drop("air.floor_m"); }, {}) == "air.floor_m");
  CHECK(refused([](bdsmtest::MadeTable& t) { t.numbers("air1.modes", 2, 1, {1.0, 2.0}); }, {}) == "modes");
  CHECK(refused([](bdsmtest::MadeTable& t) { t.numbers("air1.step_hz", 1, 1, {12.53}); }, {}) == "step_hz");
  // Frequencies so low that the slow samples would begin after the first one that add() may be asked for.
  MadeGrid slow = known;
  slow.first = 1, slow.frequencies = 4;
  CHECK(refused([&](bdsmtest::MadeTable& t) { slow.put(t); }, {}) == "step_hz");
  // Two sets of sources in use, and one between them that is not there: init() copies all from first to last.
  const auto two_sets = [&](bdsmtest::MadeTable& t, bool between) {
    std::vector<double> which(static_cast<std::size_t>(known.frequencies), 1.0);
    which.back() = 3.0;
    t.numbers("air1.set", which.size(), 1, which);
    t.numbers("source3", 5, 6, known.source);
    if (between) t.numbers("source2", 5, 6, known.source);
  };
  CHECK(refused([&](bdsmtest::MadeTable& t) { two_sets(t, true); }, {}) == "");
  CHECK(refused([&](bdsmtest::MadeTable& t) { two_sets(t, false); }, {}) == "set");
  // A grid without modes that has something to drive them with after all.
  CHECK(refused([](bdsmtest::MadeTable& t) { t.numbers("air1.modes", 2, 1, {0.0, 0.0}); }, {}) == "mode");
  for (const std::string name : {"mode.decay_per_s", "mode.angular_per_s", "mode.pattern"}) {
    CAPTURE(name);
    CHECK(refused({}, [&](bdsmtest::MadeTable& t) { t.drop(name); }) == name);
    CHECK(refused({}, [&](bdsmtest::MadeTable& t) { t.shorten(name); }) != "");
  }
  // Numbers that are none, or without end.
  using Limits = std::numeric_limits<double>;
  for (const double x : {Limits::quiet_NaN(), Limits::infinity()}) {
    CAPTURE(x);
    for (const std::string name : {"wave", "share", "strength_step", "mode_step", "rest_step"}) {
      CAPTURE(name);
      CHECK(refused([&](bdsmtest::MadeTable& t) { t.spoil("air1." + name, x); }, {}) == name);
    }
    CHECK(refused([&](bdsmtest::MadeTable& t) { t.spoil("source1", x); }, {}) == "set");
    CHECK(refused({}, [&](bdsmtest::MadeTable& t) { t.spoil("mode.pattern", x); }) == "mode.pattern");
  }
  CHECK(refused({}, [](bdsmtest::MadeTable& t) { t.numbers("mode.angular_per_s", 2, 1, {900.0, 800.0}); }) ==
        "mode.angular_per_s");
  // The modes are in order by their frequencies without loss. With it a mode may lie below the one before:
  // these two are from the piano's file, the second one mostly the air's.
  const auto two = [](std::vector<double> angular, std::vector<double> decay) {
    return [=](bdsmtest::MadeTable& t) {
      t.numbers("mode.angular_per_s", 2, 1, angular), t.numbers("mode.decay_per_s", 2, 1, decay);
    };
  };
  CHECK(refused({}, two({5305.8, 5134.4}, {54.8, 1466.9})) == "");
  CHECK(refused({}, two({5305.8, 5134.4}, {1466.9, 54.8})) == "mode.angular_per_s");
  CHECK(refused({}, two({900.0, 900.0}, {7.0, 7.0})) == "");
}
