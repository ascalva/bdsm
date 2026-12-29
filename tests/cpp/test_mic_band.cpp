// -- Tests / MicBand: how a microphone hears the board above 1.7 kHz ----------------------------------------
// OBJECT:    output/mic_band.hpp: the responses of a band for a place, from the ways to the board and a file
//            with the board's answers.
// INVARIANT: the responses' spectrum is the integral of mic_band.hpp's overview, worked out here by summing
//            over the board in steps of a few millimeters.
// ENFORCED:  ctest, from this file.
// SEE:       mic_files_fixture.hpp (the made-up board); test_mic_ways.cpp (the ways); test_mic_builder.cpp.
//
// The reference. Without lid, rim and floor there is one way from the microphone to each point of the board,
// the straight one, so the pressure on the board is known in one line. Times a wave, times the board's
// answer, summed over the board and the waves, that is what the microphone hears of a pattern. The band gets
// there through histories, bumps, two kinds of fast transforms and sums in 8 bits, and back into time.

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

#include "bdsm/output/mic_band.hpp"
#include "bdsm/output/mic_ways.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "mic_files_fixture.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::ModeTable;
using bdsm::Status;
using bdsm::output::MicBand;
using bdsm::output::MicPulls;
using bdsm::output::MicShot;
using bdsm::output::MicWays;
using bdsm::output::Vec3;
using mic_fixture::kBoardLong;
using mic_fixture::kBoardWide;
using mic_fixture::MadeBand;
using Complex = std::complex<double>;

constexpr double kPi = 3.14159265358979323846, kSound = 343.0;
/// The board alone, as if it lay in an endless mirror.
const std::vector<double> kBoardOnly{0, 0, 0, kBoardLong, 0, 0, 0, kBoardWide, 0};

/// A place, and what the builder works out for it before the bands begin.
MicShot shot_at(Vec3 place, Vec3 aim, double pressure, bool moving) {
  MicShot s;
  s.place = place, s.aim = (1.0 / length(aim)) * aim;
  s.pressure = pressure, s.motion = 1.0 - pressure;
  s.moving = moving;
  const Vec3 near{std::clamp(place.x, 0.0, kBoardLong), std::clamp(place.y, 0.0, kBoardWide), 0.0};
  s.first_s = length(place - near) / kSound;
  s.straight_m = length(place - near);
  s.sound_m_s = kSound, s.absorb_per_m = 0.02;
  return s;
}

/// A band made from a file, the ways, and room for one thread. `along`: the file has patterns along the
/// strings too; `pulls`: whether the band is asked for them.
struct Made {
  explicit Made(const MadeBand& known, const std::vector<double>& walls = kBoardOnly,
                const MadeBand* along = nullptr, MicPulls pulls = MicPulls::two) {
    bdsmtest::MadeTable t;
    t.numbers("board.size_m", 2, 1, {kBoardLong, kBoardWide});
    known.put(t);
    if (along != nullptr) along->put_answers(t, "along_");
    file = t.file();
    REQUIRE(table.open(file) == Status::ok);
    REQUIRE(MicBand::missing(table, known.number, pulls) == nullptr);
    memory.emplace_back(MicBand::required_bytes(table, known.number, pulls));
    REQUIRE(band.init(memory.back(), table, known.number, pulls) == Status::ok);
    REQUIRE(memory.back().used() == MicBand::required_bytes(table, known.number, pulls));
    memory.emplace_back(MicWays::required_bytes());
    REQUIRE(ways.init(memory.back(), walls) == Status::ok);
  }
  /// All pieces one after the other, or in the order that `order` makes of 0 .. n - 1. The scratch space is
  /// full of bytes that are no numbers whenever a piece begins.
  void run(const MicShot& shot, const std::function<int(int, int)>& order = {}) {
    memory.emplace_back(band.scratch());
    std::byte* const scratch = memory.back().alloc<std::byte>(band.scratch()).data();
    const auto phase = [&](int pieces, auto&& piece) {
      for (int i = 0; i < pieces; ++i) {
        std::fill(scratch, scratch + band.scratch(), std::byte{0xff});
        piece(order ? order(i, pieces) : i);
      }
    };
    ways.find(shot.place, shot.aim);
    band.begin(shot.moving);
    phase(band.gathers(), [&](int i) { band.gather(i, ways, shot, 0, scratch); });
    phase(band.answers(), [&](int i) { band.answer(i, scratch); });
    phase(band.backs(), [&](int i) { band.back(i, scratch); });
  }
  /// The spectrum of pattern q's response at `hz`, time counted from the first sound.
  [[nodiscard]] Complex spectrum(int q, double hz) const {
    Complex sum = 0.0;
    for (int t = 0; t < band.turn(); ++t)
      sum += static_cast<double>(band.at(t, q / 8)[q % 8]) *
             std::polar(1.0, -2.0 * kPi * hz * (t - MicBand::kLead) / bdsm::output::kMicRate);
    return sum;
  }
  std::vector<std::byte> file;
  ModeTable table;
  std::deque<HeapArena> memory;  // an arena cannot be moved, and need not be in here
  MicBand band;
  MicWays ways;
};

/// F_n for some waves at one frequency: the pressure that the microphone, used as a source, makes on the
/// board, times each wave, summed over squares of 5 mm or less; time counted from the first sound.
std::vector<Complex> on_waves(const MicShot& shot, double hz, const std::vector<std::array<int, 2>>& waves) {
  constexpr int kLong = 480, kWide = 336;
  const double dx = kBoardLong / kLong, dy = kBoardWide / kWide, k = 2.0 * kPi * hz / kSound;
  std::vector<Complex> out(waves.size());
  std::vector<Complex> line(waves.size());  // one row's sums across the board
  std::vector<double> across(waves.size() * kWide);
  for (std::size_t n = 0; n < waves.size(); ++n)
    for (int j = 0; j < kWide; ++j)
      across[n * kWide + static_cast<std::size_t>(j)] = std::sin(waves[n][1] * kPi * (j + 0.5) / kWide);
  std::vector<Complex> p(kWide);
  for (int i = 0; i < kLong; ++i) {
    for (int j = 0; j < kWide; ++j) {
      const Vec3 way =
          shot.place - Vec3{(i + 0.5) * dx, (j + 0.5) * dy, 0.0};  // from the board to the microphone
      const double size = length(way), along = dot(way, shot.aim) / size;
      const double strength = std::exp(-shot.absorb_per_m * (size - shot.straight_m)) / (2.0 * kPi * size) *
                              (shot.pressure - shot.motion * along);
      p[static_cast<std::size_t>(j)] = strength * std::polar(1.0, -k * (size - shot.first_s * kSound));
    }
    for (std::size_t n = 0; n < waves.size(); ++n) {
      Complex sum = 0.0;
      for (std::size_t j = 0; j < kWide; ++j) sum += p[j] * across[n * kWide + j];
      out[n] += sum * std::sin(waves[n][0] * kPi * (i + 0.5) / kLong) * dx * dy;
    }
  }
  if (shot.place.z < 0.0)
    for (Complex& f : out) f = -f;  // it arrives at the lower face
  return out;
}

/// How far the band is off, over all patterns and `frequencies` of its frequencies, as a part of the whole.
double off(const Made& m, const MadeBand& known, const MicShot& shot, int frequencies) {
  double wrong = 0.0, whole = 0.0;
  for (int i = 0; i < frequencies; ++i) {
    int f = static_cast<int>((i + 0.5) * known.frequencies / frequencies);
    if (shot.moving) f = f / 2 * 2;  // the odd ones are left out while the hand moves
    const double hz = known.hz(f);
    const std::vector<Complex> waves = on_waves(shot, hz, known.at(f));
    for (int q = 0; q < known.patterns; ++q) {
      Complex right = 0.0;
      for (std::size_t n = 0; n < waves.size(); ++n)
        right += known.answer(q, f, static_cast<int>(n)) * waves[n];
      right *= known.fade(hz);
      wrong += std::norm(m.spectrum(q, hz) - right);
      whole += std::norm(right);
    }
  }
  return std::sqrt(wrong / whole);
}

}  // namespace

// One wave in every group, so nothing can be left out, and the bands show how exact the histories, the cells
// and the transforms are. Measured: 0.2 to 0.75 % off in the lowest band, 0.8 % in the middle one, 0.5 to 1 %
// in the highest, whose cells are half a wave wide (25 December 2026).
TEST_CASE("one wave of the board over an endless mirror", "[mic_band]") {
  struct Case {
    int number;
    std::array<int, 2> wave;
    Vec3 place;
    double pressure;
    double most;  // off by, as a part of the whole
  };
  for (const Case& c :
       {Case{0, {17, 9}, {0.9, 0.7, 0.3}, 1.0, 0.004}, Case{0, {3, 21}, {0.5, 1.2, -0.4}, 0.5, 0.01},
        Case{0, {24, 2}, {2.9, 0.8, 0.9}, 0.0, 0.01}, Case{1, {40, 25}, {0.9, 0.7, 0.3}, 0.5, 0.012},
        Case{1, {11, 33}, {0.7, 3.1, 0.8}, 1.0, 0.012}, Case{2, {60, 31}, {1.6, 0.3, 0.25}, 1.0, 0.012},
        Case{2, {30, 52}, {1.1, 2.4, 1.0}, 0.5, 0.015}}) {
    CAPTURE(c.number, c.wave[0], c.wave[1], c.place.x, c.place.y, c.place.z);
    const MadeBand known(c.number, 16, 1, 21, c.wave);
    Made m(known);
    const MicShot shot = shot_at(c.place, {0.3, -0.2, -0.9}, c.pressure, false);
    m.run(shot);
    CHECK(off(m, known, shot, 9) < c.most);
  }
}

// A board that moves in waves shorter than the air's: the cells follow the file's waves, not the air alone.
// With the cells that the air needs, 128 along this board and 96 across it, wave 150 would look like wave 106
// and the file is refused. All that a microphone hears of so short a wave comes from the board's edges, where
// the cells are nearly as long as half a wave: alone it comes out a quarter and a third too strong (0.24 and
// 0.34 off). A real board does not move at its edges, and the cells put the whole of its waves 1 to 4 % off
// (ADR-0007 13.10; 26 December 2026).
TEST_CASE("waves shorter than the air's", "[mic_band]") {
  for (const std::array<int, 2>& wave : {std::array<int, 2>{150, 25}, std::array<int, 2>{40, 111}}) {
    CAPTURE(wave[0], wave[1]);
    const MadeBand known(1, 16, 1, 21, wave);
    Made m(known);
    const MicShot shot = shot_at({0.9, 0.7, 0.3}, {0.3, -0.2, -0.9}, 0.5, false);
    m.run(shot);
    const double part = off(m, known, shot, 9);
    CAPTURE(part);
    CHECK(part < 0.36);
  }
}

// A band of 48 frequencies needs so few numbers a second that the first sound's bump begins before the window
// does. What is before the beginning is the window's end, and must come back from there.
TEST_CASE("a sound at the window's beginning", "[mic_band]") {
  MadeBand known(0, 16, 1, 26, {17, 9});
  known.keep(3, 2300.0, 2780.0);
  Made m(known);
  const MicShot shot = shot_at({0.9, 0.7, 0.3}, {0.3, -0.2, -0.9}, 0.5, false);
  m.run(shot);
  CHECK(off(m, known, shot, 9) < 0.01);
}

// Many waves at random: now the band leaves out those that this place hardly hears, up to the shares that are
// written in mic_band.cpp: -32, -27 and -21 dB, which are 2.5, 4.5 and 9 percent; and -28, -20 and -15 dB, 4,
// 10 and 18 percent, while the hand moves. Measured: 2.6, 3.7 and 9.8 % at rest, 4.2, 12 and 17 % moving (25
// December 2026).
TEST_CASE("only waves that matter are left in", "[mic_band]") {
  const double at_rest[3] = {0.03, 0.045, 0.11}, moving[3] = {0.048, 0.13, 0.19};
  for (int number = 0; number < MicBand::kBands; ++number) {
    CAPTURE(number);
    const MadeBand known(number, 32, 200, 22);
    Made m(known);
    MicShot shot = shot_at({1.2, 0.5, 0.45}, {0.0, 0.0, -1.0}, 0.5, false);
    m.run(shot);
    CHECK(off(m, known, shot, 6) < at_rest[number]);
    shot.moving = true;
    m.run(shot);
    CHECK(off(m, known, shot, 6) < moving[number]);
  }
}

// A real microphone has a curve for the pressure and one for the motion. Two flat curves are an ideal
// pattern. Measured: 4e-6 off, the rounding of single precision; but a rounding may also tip the choice of
// waves, and one of the smallest is worth some 1e-4 (25 December 2026).
TEST_CASE("two curves are a pattern", "[mic_band]") {
  for (const int number : {0, 2}) {
    CAPTURE(number);
    const MadeBand known(number, 16, 50, 23);
    Made ideal(known), real(known);
    MicShot shot = shot_at({1.2, 0.5, 0.45}, {0.5, 0.1, -1.0}, 0.7, false);
    ideal.run(shot);
    std::vector<float> curves;
    for (int f = 0; f < known.frequencies; ++f) curves.insert(curves.end(), {0.7F, 0.0F, 0.3F, 0.0F});
    shot.curves = curves.data();
    shot.pressure = 9.0, shot.motion = 9.0;  // nobody reads them now
    real.run(shot);
    double wrong = 0.0, whole = 0.0;
    for (int t = 0; t < ideal.band.turn(); ++t)
      for (int q = 0; q < known.patterns; ++q) {
        const double a = static_cast<double>(ideal.band.at(t, q / 8)[q % 8]),
                     b = static_cast<double>(real.band.at(t, q / 8)[q % 8]);
        wrong += (a - b) * (a - b), whole += a * a;
      }
    CHECK(whole > 0.0);
    CHECK(std::sqrt(wrong / whole) < 1e-3);

    // A curve that turns the phase by a quarter at every frequency turns the whole response's.
    for (std::size_t f = 0; f < curves.size(); f += 4)
      curves[f] = 0.0F, curves[f + 1] = 0.7F, curves[f + 2] = 0.0F, curves[f + 3] = 0.3F;
    Made turned(known);
    turned.run(shot);
    const double hz = known.hz(known.frequencies / 2);
    double off_by = 0.0, size = 0.0;
    for (int q = 0; q < known.patterns; ++q) {
      const Complex right = Complex(0.0, 1.0) * ideal.spectrum(q, hz);
      off_by += std::norm(turned.spectrum(q, hz) - right), size += std::norm(right);
    }
    CHECK(std::sqrt(off_by / size) < 1e-3);

    // And one that delays by 0.3 ms, by another angle at each frequency: every frequency has to take its own
    // entry, also while the hand moves and every second one is left out.
    constexpr double kLater = 3e-4;  // [s]
    for (std::size_t f = 0; f < curves.size() / 4; ++f) {
      const Complex turn = std::polar(1.0, -2.0 * kPi * kLater * known.hz(static_cast<int>(f)));
      curves[4 * f] = static_cast<float>(0.7 * turn.real()),
                 curves[4 * f + 1] = static_cast<float>(0.7 * turn.imag());
      curves[4 * f + 2] = static_cast<float>(0.3 * turn.real()),
                     curves[4 * f + 3] = static_cast<float>(0.3 * turn.imag());
    }
    for (const bool moving : {false, true}) {
      CAPTURE(moving);
      MicShot plain = shot_at({1.2, 0.5, 0.45}, {0.5, 0.1, -1.0}, 0.7, moving);
      ideal.run(plain);
      shot.moving = moving;
      turned.run(shot);
      off_by = size = 0.0;
      for (int f = 0; f < known.frequencies; f += 20)
        for (int q = 0; q < known.patterns; ++q) {
          const double at = known.hz(f);
          const Complex right = std::polar(1.0, -2.0 * kPi * kLater * at) * ideal.spectrum(q, at);
          off_by += std::norm(turned.spectrum(q, at) - right), size += std::norm(right);
        }
      CHECK(std::sqrt(off_by / size) < 1e-3);
    }
  }
}

// Threads take the pieces of a phase as they come. So the bits must not depend on the order, nor on what a
// thread's scratch space held before.
TEST_CASE("pieces in any order", "[mic_band]") {
  const MadeBand known(1, 32, 60, 24);
  for (const bool moving : {false, true}) {
    CAPTURE(moving);
    Made one(known), other(known);
    const MicShot shot = shot_at({0.4, 1.0, 0.6}, {0.0, 0.0, -1.0}, 0.5, moving);
    one.run(shot);
    MicShot before = shot;  // another place first: nothing of it may be left
    before.place.x = 1.9;
    other.run(before);
    other.run(shot, [](int i, int n) { return n - 1 - i; });
    bool same = true;
    for (int t = 0; t < one.band.turn(); ++t)
      for (int g = 0; g < one.band.groups(); ++g)
        for (int l = 0; l < 8; ++l) same = same && one.band.at(t, g)[l] == other.band.at(t, g)[l];
    CHECK(same);
    CHECK(one.band.turn() == (moving ? 768 : 1536));
  }
}

// Two kinds of patterns in one file, each with waves and answers of its own. The sums over the board are made
// once for both; still each kind has to sound as if it were alone, to the bit, and a band that is asked for
// the first one only must not know of the other.
TEST_CASE("two kinds of patterns", "[mic_band]") {
  for (const int number : {0, 1, 2}) {
    CAPTURE(number);
    const MadeBand others(number, 48, 60, 27), along(number, 16, 45, 28);
    Made both(others, kBoardOnly, &along, MicPulls::three), first(others, kBoardOnly, &along);
    Made alone(others), second(along);
    REQUIRE((both.band.others() == 6 && both.band.groups() == 8));
    REQUIRE((first.band.others() == 6 && first.band.groups() == 6));
    CHECK(MicBand::groups(both.table, number, false) == 6);
    CHECK(MicBand::groups(both.table, number, true) == 2);
    for (const bool moving : {false, true}) {
      CAPTURE(moving);
      const MicShot shot = shot_at({1.7, 0.3, 0.8}, {-0.2, 0.4, -1.0}, 0.6, moving);
      for (Made* const m : {&both, &first, &alone, &second}) m->run(shot);
      bool same = true, sounds = false;
      for (int t = 0; t < both.band.turn(); ++t)
        for (int g = 0; g < both.band.groups(); ++g)
          for (int l = 0; l < 8; ++l) {
            const float right = g < 6 ? alone.band.at(t, g)[l] : second.band.at(t, g - 6)[l];
            same = same && both.band.at(t, g)[l] == right && (g >= 6 || first.band.at(t, g)[l] == right);
            sounds = sounds || right != 0.0F;
          }
      CHECK(same);
      CHECK(sounds);
    }
  }
}

// Each array of the file is missed when it is not there, and refused when it does not fit the others.
TEST_CASE("a file that does not fit is refused", "[mic_band]") {
  const MadeBand known(2, 16, 3, 25);
  const auto refused = [&](const std::function<void(bdsmtest::MadeTable&)>& spoil) -> std::string {
    bdsmtest::MadeTable t;
    t.numbers("board.size_m", 2, 1, {kBoardLong, kBoardWide});
    known.put(t);
    spoil(t);
    const std::vector<std::byte> file = t.file();
    ModeTable table;
    REQUIRE(table.open(file) == Status::ok);
    const char* const name = MicBand::missing(table, 2);
    if (name == nullptr) return "";
    HeapArena memory(1 << 20);
    MicBand band;
    CHECK(band.init(memory, table, 2) == Status::invalid_argument);
    return name;
  };
  CHECK(refused([](bdsmtest::MadeTable&) {}).empty());
  for (const std::string name : {"window_s", "edge_hz", "first", "frequencies", "patterns", "functions",
                                 "function", "answer", "step", "power"}) {
    CAPTURE(name);
    CHECK(refused([&](bdsmtest::MadeTable& t) { t.drop("band2." + name); }) == name);
    if (name.size() > 5) CHECK(refused([&](bdsmtest::MadeTable& t) { t.shorten("band2." + name); }) != "");
  }
  CHECK(refused([](bdsmtest::MadeTable& t) { t.drop("board.size_m"); }) == "board.size_m");
  CHECK(refused([](bdsmtest::MadeTable& t) { t.numbers("board.size_m", 2, 1, {9.0, 1.45}); }) ==
        "board.size_m");
  CHECK(refused([](bdsmtest::MadeTable& t) { t.numbers("band2.window_s", 1, 1, {0.0213}); }) == "window_s");
  CHECK(refused([](bdsmtest::MadeTable& t) { t.numbers("band2.first", 1, 1, {157.0}); }) == "first");  // odd
  CHECK(refused([](bdsmtest::MadeTable& t) { t.numbers("band2.patterns", 1, 1, {17.0}); }) == "patterns");
  CHECK(refused([](bdsmtest::MadeTable& t) {
          t.numbers("band2.edge_hz", 4, 1, {7400, 7400, 12000, 14000});
        }) == "edge_hz");
  // Numbers that are none, or without end.
  using Limits = std::numeric_limits<double>;
  for (const double x : {Limits::quiet_NaN(), Limits::infinity()})
    for (const std::string name : {"edge_hz", "step", "power"}) {
      CAPTURE(name, x);
      CHECK(refused([&](bdsmtest::MadeTable& t) { t.spoil("band2." + name, x); }) == name);
    }
  // The arrays for the pulls along the strings, when these are asked for; else nobody looks at them.
  const MadeBand along(2, 32, 4, 29);
  for (const std::string name :
       {"along_patterns", "along_functions", "along_function", "along_answer", "along_step", "along_power"}) {
    CAPTURE(name);
    bdsmtest::MadeTable t;
    t.numbers("board.size_m", 2, 1, {kBoardLong, kBoardWide});
    known.put(t), along.put_answers(t, "along_");
    for (const bool gone : {false, true}) {
      gone ? t.drop("band2." + name) : t.shorten("band2." + name);
      const std::vector<std::byte> file = t.file();
      ModeTable table;
      REQUIRE(table.open(file) == Status::ok);
      const char* const its = MicBand::missing(table, 2, MicPulls::three);
      REQUIRE(its != nullptr);
      CHECK(its == name);
      CHECK(MicBand::missing(table, 2) == nullptr);
    }
  }
}
