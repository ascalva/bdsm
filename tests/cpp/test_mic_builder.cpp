// -- Tests / MicBuilder: a table for any place --------------------------------------------------------------
// OBJECT:    output/mic_builder.hpp: from a request and the two files to a table for the filters.
// INVARIANT: a table is what its parts say, at the right time, whoever does the work.
// ENFORCED:  ctest, from this file.
// SEE:       mic_files_fixture.hpp (the small piano); test_mic_ways.cpp, test_mic_band.cpp, test_mic_low.cpp
//            and test_mic_tables.cpp (the parts by themselves, against what is known from elsewhere).
//
// The parts have tests of their own. Here they are made once more, one by one, for the same place, and their
// responses are added up by hand; what the builder's table sounds like must be that sum.
//
// Two pianos: one whose board fills its rectangle, with two grids and three bands, and one with a bent side,
// with three grids and two bands.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/output/mic_builder.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "mic_files_fixture.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::ModeTable;
using bdsm::Status;
using bdsm::output::kMicRate;
using bdsm::output::MicBand;
using bdsm::output::MicBuilder;
using bdsm::output::MicKind;
using bdsm::output::MicLayer;
using bdsm::output::MicLow;
using bdsm::output::MicModes;
using bdsm::output::MicPlan;
using bdsm::output::MicPulls;
using bdsm::output::MicRequest;
using bdsm::output::MicShot;
using bdsm::output::MicWays;
using bdsm::output::RealFft;
using bdsm::output::Vec3;
using bdsm::output::Wall;
using mic_fixture::Files;
using mic_fixture::MadeFiles;
using Complex = std::complex<double>;

constexpr double kPi = 3.14159265358979323846, kSound = 343.0;

/// A builder for one sample rate, with its plan.
struct Made {
  Made(const Files& files, double rate, MicPulls pulls = MicPulls::two) {
    REQUIRE(files.ok);
    MicPlan::Spec cut;
    cut.sample_rate = rate, cut.patterns = MicBuilder::patterns(files.board, pulls), cut.seconds = 1.0;
    memory.emplace_back(MicPlan::required_bytes(cut));
    REQUIRE(plan.init(memory.back(), cut) == Status::ok);
    const char* const missing = MicBuilder::missing(files.board, files.air, pulls);
    REQUIRE((missing == nullptr ? std::string() : std::string(missing)) == "");
    const std::size_t bytes = MicBuilder::required_bytes(files.board, files.air, plan, pulls);
    memory.emplace_back(bytes);
    REQUIRE(builder.init(memory.back(), files.board, files.air, plan, pulls) == Status::ok);
    REQUIRE(memory.back().used() == bytes);
    table.assign(plan.numbers(), std::numeric_limits<double>::quiet_NaN());
  }
  /// Scratch space for one more thread, full of bytes that are no numbers.
  std::byte* scratch() {
    memory.emplace_back(builder.scratch());
    std::byte* const s = memory.back().alloc<std::byte>(builder.scratch()).data();
    std::fill(s, s + builder.scratch(), std::byte{0xff});
    return s;
  }
  /// The response that the filters give with the table: every part back into samples, at its place. [sample
  /// after the force][pattern]. (That the filters do give it, test_mic_tables.cpp has shown.)
  [[nodiscard]] std::vector<double> response(int samples) const {
    const auto q = static_cast<std::size_t>(plan.patterns());
    std::vector<double> h(static_cast<std::size_t>(samples) * q);
    for (int j = 0; j < MicPlan::kLayers; ++j) {
      const MicLayer& l = plan.layer(j);
      HeapArena a(RealFft<double>::required_bytes(l.size));
      RealFft<double> fft;
      REQUIRE(fft.init(a, l.size) == Status::ok);
      const auto n = static_cast<std::size_t>(l.size);
      std::vector<double> re(8 * (n / 2 + 1)), im(re), x(8 * n), work(fft.work());
      for (int p = 0; p < l.parts; ++p)
        for (int g = 0; g < l.groups; ++g) {
          std::fill(re.begin(), re.end(), 0.0), std::fill(im.begin(), im.end(), 0.0);
          for (int k = 0; k < l.bins[static_cast<std::size_t>(p)]; ++k)
            for (std::size_t i = 0; i < 8; ++i) {
              re[8 * static_cast<std::size_t>(k) + i] = table[plan.at(j, p, k, g) + i];
              im[8 * static_cast<std::size_t>(k) + i] = table[plan.at(j, p, k, g) + 8 + i];
            }
          fft.inverse(re.data(), im.data(), x.data(), work.data());
          for (int t = -l.guard; t < l.hop + l.guard; ++t) {
            const int at = l.start + p * l.hop + t;
            if (at < 0 || at >= samples) continue;
            const auto from = static_cast<std::size_t>((t + l.size) % l.size);
            for (std::size_t i = 0; i < 8; ++i)
              h[static_cast<std::size_t>(at) * q + static_cast<std::size_t>(8 * g) + i] += x[8 * from + i];
          }
        }
    }
    return h;
  }
  std::deque<HeapArena> memory;
  MicPlan plan;
  MicBuilder builder;
  std::vector<double> table;
};

/// The spectrum of pattern q of a response at `hz`, time counted from sample `zero` on.
Complex spectrum(const std::vector<double>& h, std::size_t patterns, std::size_t q, double hz, double rate,
                 double zero) {
  Complex sum = 0.0;
  for (std::size_t t = 0; t * patterns < h.size(); ++t)
    sum += h[t * patterns + q] * std::polar(1.0, -2.0 * kPi * hz * (static_cast<double>(t) - zero) / rate);
  return sum;
}

}  // namespace

// The parts, made by hand for the place that the builder takes. The first sound comes from the nearest point
// of the board, and at rest the way there is rounded down to a whole sample. Measured: 2e-6 of the loudest
// sample, the rounding of single precision (25 December 2026).
//
// Three times: at rest, while the hand moves, and for a kind whose curves jump from each frequency to the
// next, so that a part that read another one's stretch of them would sound of something else. Such curves
// make tones that last longer than a board's, and the table cuts them off: 4e-5 of the loudest sample, and
// 2e-4 for the bent piano, whose third grid has such tones up to 4.7 kHz (they are missing from 50 ms after
// the first sound on, 26 December 2026).
TEST_CASE("a table is the sum of its bands and grids", "[mic_builder]") {
  const bool bent = GENERATE(false, true);
  CAPTURE(bent);
  MadeFiles made(61, bent);
  int all = 0;
  for (const auto& band : made.bands) all += band.frequencies;
  for (const auto& grid : made.grids) all += grid.frequencies;
  mic_fixture::Dice dice(64);
  std::vector<double> jumps;
  for (int i = 0; i < 4 * all; ++i) jumps.push_back(dice.between(-1.0, 1.0));
  made.air.numbers("kind.moving_coil", static_cast<std::size_t>(all), 4, jumps);
  const std::vector<float> curves(jumps.begin(), jumps.end());
  const Files files(made);
  Made m(files, 48000.0);
  std::byte* const scratch = m.scratch();
  for (const int round : {0, 1, 2}) {
    CAPTURE(round);
    const bool moving = round == 1;
    MicRequest r;
    r.place = {1.3, 1.9, 0.7}, r.aim = {-1.0, -4.0, -2.0}, r.pressure = 0.4, r.moving = moving;
    r.kind = round == 2 ? MicKind::moving_coil : MicKind::ideal;
    const double delay = m.builder.build(r, m.table, scratch);
    CHECK(m.builder.complete());

    MicShot shot;
    shot.place = r.place, shot.aim = (1.0 / length(r.aim)) * r.aim;
    shot.pressure = 0.4, shot.motion = 0.6, shot.moving = moving;
    shot.curves = round == 2 ? curves.data() : nullptr;
    const double way = length(shot.place - made.walls.nearest(shot.place)) / kSound * 48000.0;
    CHECK(std::abs(m.builder.way() - (moving ? way : std::floor(way))) < 1e-9);
    CHECK(delay == m.builder.way() - (m.plan.start() + 8));
    shot.first_s = m.builder.way() / 48000.0,
    shot.straight_m =
        length(shot.place - made.walls.nearest({shot.place.x, mic_fixture::kBoardWide - 0.3, 0.0}));
    shot.sound_m_s = kSound, shot.absorb_per_m = 0.02;

    // Each part's response from 8 samples before the first sound on, one after the other, [sample][pattern].
    constexpr int kSamples = 8000, kPatterns = 48;
    int before = 0;  // the frequencies of the parts before
    std::vector<double> right(static_cast<std::size_t>((kSamples + 8) * kPatterns));
    const auto add = [&](int t, int g, int l, double x) {
      right[static_cast<std::size_t>((t + 8) * kPatterns + 8 * g + l)] += x;
    };
    HeapArena ways_memory(MicWays::required_bytes());
    MicWays ways;
    REQUIRE(ways.init(ways_memory, made.walls.corner, made.walls.outline()) == Status::ok);
    ways.find(shot.place, shot.aim);
    for (int b = 0; b < MicBand::kBands; ++b) {
      REQUIRE(MicBand::there(files.board, b) == (b > 0 || !bent));
      if (!MicBand::there(files.board, b)) continue;
      HeapArena memory(MicBand::required_bytes(files.board, b));
      MicBand band;
      REQUIRE(band.init(memory, files.board, b) == Status::ok);
      HeapArena room(band.scratch());
      std::byte* const its = room.alloc<std::byte>(band.scratch()).data();
      band.begin(moving);
      for (int i = 0; i < band.gathers(); ++i) band.gather(i, ways, shot, before, its);
      before += band.frequencies();
      for (int i = 0; i < band.answers(); ++i) band.answer(i, its);
      for (int i = 0; i < band.backs(); ++i) band.back(i, its);
      const int end = band.samples();
      for (int at = MicBand::kLead - 8; at < end; ++at)
        for (int g = 0; g < band.groups(); ++g)
          for (int l = 0; l < 8; ++l) {
            const double left = (end - at - 0.5) / band.fade();
            const double fade = left < 1.0 ? 0.5 - 0.5 * std::cos(kPi * left) : 1.0;
            add(at - MicBand::kLead, g, l, fade * static_cast<double>(band.at(at, g)[l]));
          }
    }
    const MicModes modes(files.board);
    for (int n = 0; n < MicLow::kGrids; ++n) {
      REQUIRE(MicLow::there(files.air, n) == (n < 2 || bent));
      if (!MicLow::there(files.air, n)) continue;
      HeapArena memory(MicLow::required_bytes(files.air, modes, n, kSamples));
      MicLow low;
      REQUIRE(low.init(memory, files.air, modes, n, kSamples) == Status::ok);
      HeapArena room(low.scratch());
      std::byte* const its = room.alloc<std::byte>(low.scratch()).data();
      for (int i = 0; i < low.hears(); ++i) low.hear(i, shot, before, its);
      before += low.frequencies();
      for (int i = 0; i < low.rings(); ++i) low.ring(i, its);
      for (int i = 0; i < low.joins(); ++i) low.join(i);
      std::vector<float> row(static_cast<std::size_t>(8 * low.groups()));
      for (int t = -8; t < kSamples; ++t) {
        std::fill(row.begin(), row.end(), 0.0F);
        low.add(t, row.data());
        for (int q = 0; q < 8 * low.groups(); ++q)
          add(t, q / 8, q % 8, static_cast<double>(row[static_cast<std::size_t>(q)]));
      }
    }
    // Before the first sound the response rises over half a cosine. The table's later parts take fewer
    // patterns, and leave out what has died away.
    for (int t = -8; t < 0; ++t)
      for (int q = 0; q < kPatterns; ++q)
        right[static_cast<std::size_t>((t + 8) * kPatterns + q)] *=
            0.5 - 0.5 * std::cos(kPi * (t + 8.5) / 8.0);
    const std::vector<double> is = m.response(m.plan.start() + 8 + kSamples);
    double wrong = 0.0, most = 0.0;
    for (int t = -8; t < kSamples; ++t)
      for (int q = 0; q < kPatterns; ++q) {
        const int after = m.plan.start() + 8 + t;  // samples after the force
        int taken = 0;
        for (int j = 0; j < MicPlan::kLayers; ++j)
          if (after >= m.plan.layer(j).start) taken = m.plan.layer(j).patterns;
        if (q >= taken) continue;
        const double x = right[static_cast<std::size_t>((t + 8) * kPatterns + q)];
        wrong = std::max(wrong, std::abs(is[static_cast<std::size_t>(after * kPatterns + q)] - x));
        most = std::max(most, std::abs(x));
      }
    CHECK(most > 0.0);
    CHECK(wrong < (round < 2 ? 1e-5 : bent ? 3e-4 : 1e-4) * most);
  }
}

// Files that know the pulls along the strings, against the same files without them and against others that
// have nothing else. A table for all pulls has the patterns of both kinds in the row that the four layers
// want: with 48, 48, 32 and 16 patterns of the one and 32, 16, 16 and 8 of the other, in groups of eight,
//
//   the last layer's    the third's more    the second's    the first's
//   0 1 | a0            2 3 | a1            4 5             a2 a3
//
// Each of them has to be, to the bit, what it is where its kind is alone. And a builder that nobody asks for
// the third pull gives the same table from either file.
TEST_CASE("the pulls along the strings", "[mic_builder]") {
  const bool bent = GENERATE(false, true), moving = GENERATE(false, true);
  CAPTURE(bent, moving);
  using Along = MadeFiles::Along;
  const Files files(MadeFiles(61, bent, Along::too)), without(MadeFiles(61, bent)),
      only(MadeFiles(61, bent, Along::only));
  Made all(files, 48000.0, MicPulls::three), two(files, 48000.0), others(without, 48000.0),
      alone(only, 48000.0);
  MicRequest r;
  r.place = {0.8, 1.6, 0.9}, r.aim = {0.5, -1.0, -1.0}, r.pressure = 0.7, r.moving = moving;
  for (Made* const m : {&all, &two, &others, &alone}) m->builder.build(r, m->table, m->scratch());
  CHECK(two.table == others.table);
  CHECK(all.builder.delay() == two.builder.delay());

  struct Place {
    bool along;
    int group;
  };
  constexpr Place kRow[10] = {{false, 0}, {false, 1}, {true, 0},  {false, 2}, {false, 3},
                              {true, 1},  {false, 4}, {false, 5}, {true, 2},  {true, 3}};
  constexpr int kGroups[MicPlan::kLayers] = {10, 8, 6, 3};
  for (int j = 0; j < MicPlan::kLayers; ++j) {
    CAPTURE(j);
    const MicLayer& layer = all.plan.layer(j);
    REQUIRE(layer.groups == kGroups[j]);
    bool same = true, sounds = false;
    for (int g = 0; g < layer.groups; ++g) {
      const Place& its = kRow[g];
      const Made& from = its.along ? alone : others;
      REQUIRE(its.group < from.plan.layer(j).groups);
      for (int p = 0; p < layer.parts; ++p)
        for (int k = 0; k < layer.bins[static_cast<std::size_t>(p)]; ++k)
          for (std::size_t i = 0; i < 16; ++i) {
            const double x = from.table[from.plan.at(j, p, k, its.group) + i];
            same = same && all.table[all.plan.at(j, p, k, g) + i] == x;
            sounds = sounds || (its.along && x != 0.0);
          }
    }
    CHECK(same);
    CHECK(sounds);
  }
}

// The kinds' curves lie one behind the other for all bands and grids; flat ones must give the ideal cardioid
// in each. A rounding may tip the choice of waves (test_mic_band.cpp's "two curves are a pattern"), so the
// limit is far above the 1e-7 that was measured (25 December 2026).
TEST_CASE("a real kind takes its own curves", "[mic_builder]") {
  const MadeFiles made;
  const Files files(made);
  Made ideal(files, 48000.0), real(files, 48000.0);
  MicRequest r;
  r.place = {0.7, 0.6, 0.4}, r.aim = {0.3, 0.1, -1.0}, r.pressure = 0.5;
  ideal.builder.build(r, ideal.table, ideal.scratch());
  r.kind = MicKind::small_cardioid, r.pressure = 1.0;  // the share is the ideal kind's alone
  real.builder.build(r, real.table, real.scratch());
  double wrong = 0.0, whole = 0.0;
  for (std::size_t i = 0; i < ideal.table.size(); ++i) {
    wrong += (ideal.table[i] - real.table[i]) * (ideal.table[i] - real.table[i]);
    whole += ideal.table[i] * ideal.table[i];
  }
  CHECK(std::sqrt(wrong / whole) < 1e-3);
  r.kind = MicKind::ribbon;  // the files have none: it falls back on the ideal kind
  r.pressure = 0.5;
  real.builder.build(r, real.table, real.scratch());
  CHECK(real.table == ideal.table);
}

// Three threads take the pieces of each phase as they come, and wait for each other at its end.
TEST_CASE("any number of workers", "[mic_builder][tsan]") {
  const MadeFiles made(61, GENERATE(false, true));
  const Files files(made);
  Made one(files, 44100.0), many(files, 44100.0);
  MicRequest r;
  r.place = {0.4, 1.0, -0.4}, r.aim = {0.0, 0.0, 1.0}, r.pressure = 0.8;
  one.builder.build(r, one.table, one.scratch());
  many.builder.build({{3.0, 3.0, 1.0}, {1.0, 0.0, 0.0}, MicKind::ideal, 0.0, true}, many.table,
                     many.scratch());  // another one before
  many.builder.begin(r, many.table);
  constexpr int kThreads = 3;
  for (int phase = 0; phase < MicBuilder::kPhases; ++phase) {
    std::atomic<int> next{0};
    const int pieces = many.builder.pieces(phase);
    std::vector<std::byte*> room;
    for (int w = 0; w < kThreads; ++w) room.push_back(many.scratch());
    std::vector<std::thread> threads;
    for (int w = 0; w < kThreads; ++w)
      threads.emplace_back([&, w] {
        // from the last piece to the first, so that no order can be relied on
        for (int i = next.fetch_add(1); i < pieces; i = next.fetch_add(1))
          many.builder.piece(phase, pieces - 1 - i, room[static_cast<std::size_t>(w)]);
      });
    for (std::thread& t : threads) t.join();
  }
  bool same = many.builder.delay() == one.builder.delay(), written = true;
  for (std::size_t i = 0; i < one.table.size(); ++i)
    same = same && one.table[i] == many.table[i], written = written && std::isfinite(one.table[i]);
  CHECK(same);
  CHECK(written);
}

// One builder for one piano after the other. The first has a band that the second has not, the second a grid
// and walls with an outline: nothing of them may stay behind.
TEST_CASE("a builder takes another piano's files", "[mic_builder]") {
  const MadeFiles made[2] = {MadeFiles(61, false), MadeFiles(61, true)};
  const Files files[2] = {Files(made[0]), Files(made[1])};
  Made alone[2] = {Made(files[0], 48000.0), Made(files[1], 48000.0)};
  MicRequest r;
  r.place = {1.2, 0.6, 0.5}, r.aim = {0.2, 0.0, -1.0}, r.pressure = 0.5;
  MicBuilder builder;
  for (const int which : {0, 1, 0, 1}) {
    CAPTURE(which);
    Made& right = alone[which];
    const ModeTable &board = files[which].board, &air = files[which].air;
    HeapArena memory(MicBuilder::required_bytes(board, air, right.plan));
    REQUIRE(builder.init(memory, board, air, right.plan) == Status::ok);
    CHECK(memory.used() == MicBuilder::required_bytes(board, air, right.plan));
    CHECK(builder.scratch() == right.builder.scratch());
    std::vector<double> table(right.table.size(), std::numeric_limits<double>::quiet_NaN());
    CHECK(builder.build(r, table, right.scratch()) == right.builder.build(r, right.table, right.scratch()));
    CHECK(table == right.table);
  }
}

// Eight tones up to 11 kHz, in the spectra of the tables for three rates. Measured against the loudest: 5e-4
// at 44.1 kHz, where the response is read between its samples, 3e-6 at 96 kHz, where every second sample is
// one of the response's own (25 December 2026).
TEST_CASE("at every sample rate the same sound", "[mic_builder]") {
  const MadeFiles made;
  const Files files(made);
  MicRequest r;
  r.place = {2.6, 0.5, 0.6}, r.aim = {-1.0, 0.0, -0.3}, r.pressure = 0.5;
  // Time counts from the force: the table's own samples and the way behind them. The way at rest is rounded
  // down to a whole sample, whose rest is in the table.
  const std::vector<double> tones{70.0, 300.0, 900.0, 1900.0, 3000.0, 5200.0, 8000.0, 11000.0};
  std::vector<Complex> first;
  for (const double rate : {48000.0, 44100.0, 96000.0}) {
    CAPTURE(rate);
    Made m(files, rate);
    const double delay = m.builder.build(r, m.table, m.scratch());
    CHECK(delay == std::floor(delay));
    const std::vector<double> h = m.response(static_cast<int>(rate));
    std::vector<Complex> all;
    double whole = 0.0;
    for (const double hz : tones)
      for (std::size_t q = 0; q < 16; ++q) all.push_back(spectrum(h, 48, q, hz, rate, -delay));
    if (first.empty()) first = all;
    double wrong = 0.0;
    for (std::size_t i = 0; i < all.size(); ++i) {
      wrong = std::max(wrong, std::abs(all[i] - first[i]));
      whole = std::max(whole, std::abs(first[i]));
    }
    CHECK(wrong < 1.5e-3 * whole);
  }
}

// Four hundred places at random in and round the case, against the distance to the walls that looking at many
// points of each gives. Where a microphone may be, it stays.
TEST_CASE("a place inside a wall is moved out", "[mic_builder]") {
  const MadeFiles made(61, GENERATE(false, true));
  const Files files(made);
  Made m(files, 48000.0);
  CHECK((m.builder.outline_m().first == nullptr) == made.walls.line.empty());
  CHECK(2 * m.builder.outline_m().rows == made.walls.line.size());
  const std::vector<double>& walls = made.walls.corner;
  const auto nearest = [&](Vec3 p) {  // the distance to the nearest wall, by looking at many points of each
    double least = 1e9;
    for (std::size_t w = 0; w < walls.size() / 9; ++w) {
      const double* const c = &walls[9 * w];
      if (c[3] > 100.0) {
        least = std::min(least, p.z - c[2]);  // the floor
        continue;
      }
      const bool cut = !made.walls.cut.empty() && made.walls.cut[w] != 0.0;
      constexpr int kMany = 200;
      for (int i = 0; i <= kMany; ++i)
        for (int j = 0; j <= kMany; ++j) {
          const double u = static_cast<double>(i) / kMany, v = static_cast<double>(j) / kMany;
          if (cut && !made.walls.holds(u * mic_fixture::kBoardLong, v * mic_fixture::kBoardWide)) continue;
          least = std::min(least, length(p - Vec3{c[0] + u * c[3] + v * c[6], c[1] + u * c[4] + v * c[7],
                                                  c[2] + u * c[5] + v * c[8]}));
        }
    }
    return least;
  };
  mic_fixture::Dice dice(62);
  int moved = 0;
  for (int n = 0; n < 400; ++n) {
    const Vec3 p{dice.between(-0.3, 2.4), dice.between(-0.3, 1.75), dice.between(-0.3, 1.1)};
    CAPTURE(p.x, p.y, p.z);
    const Vec3 is = m.builder.allowed(p);
    CHECK(nearest(is) >= MicBuilder::kNear * (1.0 - 1e-6));
    CHECK_FALSE((made.walls.holds(is.x, is.y) && is.z > -MicBuilder::kNear && is.z < MicBuilder::kOverBoard));
    const Vec3 again = m.builder.allowed(is);
    CHECK(length(again - is) < 1e-9);  // it may stay there
    if (length(is - p) > 0.0) ++moved;
  }
  CHECK(moved > 50);
  CHECK(moved < 350);
  // Good places stay, to the bit, and far ones come back to where the air is known.
  const Vec3 good{0.9, 0.7, 0.3}, far = m.builder.allowed({99.0, -99.0, -99.0});
  CHECK((m.builder.allowed(good).x == good.x && m.builder.allowed(good).y == good.y &&
         m.builder.allowed(good).z == good.z));
  CHECK((far.x == mic_fixture::kBoardLong + 5.0 && far.y == -5.0 && far.z == -0.78 + 0.08));
  // Beside the bent side, still in the rectangle, there is neither a board nor a string: at a height that no
  // microphone may have over the board it may stand here.
  const Vec3 beside{1.5, 1.2, 0.02}, there = m.builder.allowed(beside);
  CHECK((there.x == beside.x && there.y == beside.y && there.z == beside.z) == !made.walls.line.empty());
}

// missing() names what is wrong, and init() refuses the same files.
TEST_CASE("files that do not belong together are refused", "[mic_builder]") {
  const auto refused = [](const auto& spoil, bool bent = false) -> std::string {
    MadeFiles made(61, bent);
    spoil(made);
    const Files files(made);
    const char* const name = MicBuilder::missing(files.board, files.air);
    if (name == nullptr) return "";
    MicPlan::Spec cut;
    cut.patterns = {48, 48, 32, 16}, cut.seconds = 0.5;
    HeapArena plan_memory(MicPlan::required_bytes(cut)), memory(1 << 20);
    MicPlan plan;
    REQUIRE(plan.init(plan_memory, cut) == Status::ok);
    MicBuilder builder;
    CHECK(builder.init(memory, files.board, files.air, plan) == Status::invalid_argument);
    CHECK_FALSE(builder.ready());
    return name;
  };
  CHECK(refused([](MadeFiles&) {}).empty());
  CHECK(refused([](MadeFiles& m) { m.air = MadeFiles(63).air; }) == "microphones.board");
  CHECK(refused([](MadeFiles& m) { m.board.numbers("microphones.version", 1, 1, {2.0}); }) ==
        "microphones.version");
  CHECK(refused([](MadeFiles& m) { m.air.numbers("board.size_m", 2, 1, {2.1, 1.46}); }) == "board.size_m");
  CHECK(refused([](MadeFiles& m) { m.board.drop("band1.step"); }) == "step");
  CHECK(refused([](MadeFiles& m) { m.air.drop("air1.wave"); }) == "wave");
  CHECK(refused([](MadeFiles& m) { m.board.drop("mode.pattern"); }) == "mode.pattern");
  CHECK(refused([](MadeFiles& m) { m.board.numbers("layer.patterns", 4, 1, {48, 48, 49, 16}); }) ==
        "layer.patterns");
  CHECK(refused([](MadeFiles& m) { m.air.drop("air.sound_m_s"); }) == "air.sound_m_s");
  CHECK(refused([](MadeFiles& m) { m.air.numbers("air.absorb_per_m", 1, 1, {-1.0}); }) == "air.absorb_per_m");
  CHECK(refused([](MadeFiles& m) {
          m.air.shorten("wall.corner"), m.air.numbers("wall.corner", 1, 9, {0, 0, 0, 0, 1.45, 0, 2.1, 0, 0});
        }) == "wall.corner");
  CHECK(refused([](MadeFiles& m) { m.air.shorten("kind.small_cardioid"); }) == "kind.small_cardioid");
  // From 1.7 kHz on the first band or the third grid, one of them.
  CHECK(refused([](MadeFiles& m) { m.board.drop("band0.window_s"); }) == "window_s");
  CHECK(refused([](MadeFiles& m) { m.air.drop("air2.step_hz"); }, true) == "window_s");
  CHECK(refused([](MadeFiles& m) { m.bands[0].number = 0, m.bands[0].put(m.board); }, true) ==
        "air2.step_hz");
  CHECK(refused([](MadeFiles& m) { m.air.drop("air2.rest"); }, true) == "rest");
  // What is left of a band that is not there is not looked at, and counts for nothing.
  CHECK(refused([](MadeFiles& m) { m.board.numbers("band0.frequencies", 1, 1, {77.0}); }, true).empty());
  // An outline that one of the files does not know of, or knows only a part of.
  CHECK(refused([](MadeFiles&) {}, true).empty());
  CHECK(refused([](MadeFiles& m) { m.board.drop("board.outline_m"); }, true) == "board.outline_m");
  for (const std::string name : {"wall.cut", "outline.corner", "outline.corners", "outline.bites"}) {
    CAPTURE(name);
    CHECK(refused([&](MadeFiles& m) { m.air.drop(name); }, true) == name);
  }
  constexpr std::size_t kParts = MicWays::kMostParts, kCorners = MicWays::kMostCorners;
  CHECK(refused(
            [](MadeFiles& m) {
              m.air.numbers("outline.corners", kParts + 2, 1, std::vector<double>(kParts + 2, 3.0));
            },
            true) == "outline.corners");
  CHECK(refused(
            [](MadeFiles& m) {
              const std::size_t rows = m.walls.corners.size() * kCorners + 1;
              m.air.numbers("outline.corner", rows, 2, std::vector<double>(2 * rows, 0.0));
            },
            true) == "outline.corner");
  for (const double bites : {-1.0, 0.5, kParts + 1.0}) {
    CAPTURE(bites);
    CHECK(refused([&](MadeFiles& m) { m.air.numbers("outline.bites", 1, 1, {bites}); }, true) ==
          "outline.bites");
  }
  // Numbers that are none, or without end.
  using Limits = std::numeric_limits<double>;
  for (const double x : {Limits::quiet_NaN(), Limits::infinity()}) {
    CAPTURE(x);
    CHECK(refused([&](MadeFiles& m) { m.board.spoil("board.outline_m", x); }, true) == "board.outline_m");
    for (const std::string name : {"wall.corner", "wall.cut", "outline.corner", "kind.small_cardioid"}) {
      CAPTURE(name);
      CHECK(refused([&](MadeFiles& m) { m.air.spoil(name, x); }, true) == name);
    }
  }
  CHECK(bdsm::output::curves_of(MicKind::ideal) == nullptr);
}

// The same for what the pulls along the strings need, and a plan whose layers take other numbers of patterns
// than the files say: then the row of the two kinds would be another one.
TEST_CASE("files without the pulls along the strings are refused where these are asked for",
          "[mic_builder]") {
  const auto refused = [](const auto& spoil) -> std::string {
    MadeFiles made(61, true, MadeFiles::Along::too);
    spoil(made);
    const Files files(made);
    CHECK(MicBuilder::missing(files.board, files.air) == nullptr);
    const char* const name = MicBuilder::missing(files.board, files.air, MicPulls::three);
    return name == nullptr ? "" : name;
  };
  CHECK(refused([](MadeFiles&) {}).empty());
  CHECK(refused([](MadeFiles& m) { m.board.drop("band2.along_power"); }) == "along_power");
  CHECK(refused([](MadeFiles& m) { m.board.drop("mode.along"); }) == "mode.along");
  CHECK(refused([](MadeFiles& m) { m.air.drop("air2.along_strength"); }) == "along_strength");
  CHECK(refused([](MadeFiles& m) { m.air.drop("air0.along_rest"); }) == "along_rest");
  CHECK(refused([](MadeFiles& m) { m.board.drop("along.layers"); }) == "along.layers");
  for (const std::vector<double>& layers :
       {std::vector<double>{32, 16, 16, 4}, {32, 16, 24, 8}, {32, 16, 16, 0}, {32.5, 16, 16, 8}})
    CHECK(refused([&](MadeFiles& m) { m.board.numbers("along.layers", 4, 1, layers); }) == "along.layers");
  // More patterns in the last layer than the modes move.
  const auto init = [](const std::vector<double>& layers, std::array<int, MicPlan::kLayers> patterns) {
    MadeFiles made(61, true, MadeFiles::Along::too);
    made.board.numbers("along.layers", 4, 1, layers);
    const Files files(made);
    REQUIRE(MicBuilder::missing(files.board, files.air, MicPulls::three) == nullptr);
    MicPlan::Spec cut;
    cut.patterns = patterns, cut.seconds = 0.5;
    HeapArena plan_memory(MicPlan::required_bytes(cut));
    MicPlan plan;
    REQUIRE(plan.init(plan_memory, cut) == Status::ok);
    HeapArena memory(MicBuilder::required_bytes(files.board, files.air, plan, MicPulls::three));
    MicBuilder builder;
    return builder.init(memory, files.board, files.air, plan, MicPulls::three);
  };
  CHECK(init({32, 16, 16, 8}, {80, 64, 48, 24}) == Status::ok);
  CHECK(init({32, 16, 16, 8}, {80, 64, 48, 16}) == Status::invalid_argument);
  CHECK(init({32, 32, 32, 32}, {80, 80, 64, 48}) == Status::invalid_argument);
}
