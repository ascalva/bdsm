// -- Tests / MicTables: from responses to the filters' numbers ----------------------------------------------
// OBJECT:    output/mic_tables.hpp: the cut of a response into parts, with their bands and edges, at every
//            sample rate that an engine runs at.
// INVARIANT: the filters, run with a table, sound like the response that it was made from.
// ENFORCED:  ctest, from this file.
// SEE:       test_mic_plan.cpp (the cut itself); test_mic_filters.cpp (the filters, with tables of their
// own).
//
// The response is made up of forty tones that die away as a board's do, by two percent of their energy in
// each radian, and begin softly. Everything about them is known at every moment, not only at the samples of
// 48 kHz. A push on the bridge goes through the filters, and what comes out is held against the tones
// themselves.

#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_tables.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "mic_files_fixture.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::ModeTable;
using bdsm::Status;
using bdsm::output::GlidingDelay;
using bdsm::output::kMicRate;
using bdsm::output::MicFilters;
using bdsm::output::MicModes;
using bdsm::output::MicPlan;
using bdsm::output::MicResponse;
using bdsm::output::MicTables;
using mic_fixture::MadeModes;
using Complex = std::complex<double>;

constexpr double kPi = 3.14159265358979323846;
constexpr int kPatterns = 8;  ///< that sound; the filters take more, which are silent

/// A tone that dies away: A e^(s t) + its conjugate.
struct Tone {
  double hz, decay_per_s;
  Complex a;
  [[nodiscard]] double at(double t) const {
    return 2.0 * (a * std::exp(Complex(-decay_per_s, 2.0 * kPi * hz) * t)).real();
  }
};

/// The board's lower modes, up to 1.4 kHz, and higher tones that have no modes in the file.
struct Sound {
  Sound() {
    mic_fixture::Dice dice(51);
    std::vector<double> hz, decay;
    for (int m = 0; m < 20; ++m) {
      hz.push_back(45.0 * std::pow(1.196, m));  // to 1,350 Hz
      decay.push_back(0.02 * kPi * hz.back() * dice.between(1.0, 1.3));
      low.push_back({hz.back(), decay.back(), std::polar(dice.between(0.3, 1.0), dice.between(0.0, 6.28))});
    }
    modes = MadeModes(hz, decay, kPatterns, 52);
    for (int q = 0; q < kPatterns; ++q)
      for (int m = 0; m < 20; ++m) {
        const double f = 1500.0 * std::pow(1.1, m) * dice.between(0.97, 1.03);  // to 9.4 kHz
        high.push_back({f, 0.02 * kPi * f * dice.between(1.0, 1.3),
                        std::polar(dice.between(0.3, 1.0), dice.between(0.0, 6.28))});
      }
  }
  /// Pattern q's response at t seconds after the first sound. It rises over 3 ms.
  [[nodiscard]] double at(int q, double t) const {
    if (t <= 0.0) return 0.0;
    double sum = 0.0;
    for (int m = 0; m < 20; ++m) sum += modes.move(m, q) * low[static_cast<std::size_t>(m)].at(t);
    for (int m = 0; m < 20; ++m) sum += high[static_cast<std::size_t>(20 * q + m)].at(t);
    return t < 0.003 ? sum * std::pow(std::sin(0.5 * kPi * t / 0.003), 4) : sum;
  }
  std::vector<Tone> low, high;
  MadeModes modes{{}, {}, kPatterns, 0};
};

/// A plan for one rate, tables for it, and the filters that play them, for one microphone.
struct Made {
  Made(double rate, const MadeModes& known) {
    MicPlan::Spec cut;
    cut.sample_rate = rate, cut.patterns = {24, 16, 16, kPatterns}, cut.seconds = 1.0;
    memory.emplace_back(MicPlan::required_bytes(cut));
    REQUIRE(plan.init(memory.back(), cut) == Status::ok);
    bdsmtest::MadeTable t;
    known.put(t);
    file = t.file();
    REQUIRE(board.open(file) == Status::ok);
    const MicModes modes(board);
    REQUIRE(modes.missing() == nullptr);
    memory.emplace_back(MicTables::required_bytes(plan, modes));
    REQUIRE(tables.init(memory.back(), plan, modes) == Status::ok);
    REQUIRE(memory.back().used() == MicTables::required_bytes(plan, modes));
  }
  /// The table for responses that `h` gives, for a pattern and a time after the first sound [s], as numbers
  /// for one newton during a sample at 48 kHz. The pieces in the order that `order` makes of 0 .. n - 1.
  std::vector<double> make(const std::function<double(int, double)>& h, const std::vector<Complex>& ringing,
                           const std::function<int(int, int)>& order = {}) {
    const int samples = MicTables::samples(plan);
    std::vector<float> x(
        static_cast<std::size_t>((samples + MicResponse::kBefore + MicResponse::kBehind) * kPatterns));
    for (int t = 0; t < samples; ++t)
      for (int q = 0; q < kPatterns; ++q)
        x[static_cast<std::size_t>((t + MicResponse::kBefore) * kPatterns + q)] =
            static_cast<float>(h(q, t / kMicRate));
    const MicResponse r{x.data(), samples, kPatterns / 8, ringing.data()};
    memory.emplace_back(tables.scratch());
    std::byte* const scratch = memory.back().alloc<std::byte>(tables.scratch()).data();
    std::vector<double> out(plan.numbers(), std::numeric_limits<double>::quiet_NaN());
    for (int i = 0; i < tables.pieces(); ++i) {
      std::fill(scratch, scratch + tables.scratch(), std::byte{0xff});
      tables.piece(order ? order(i, tables.pieces()) : i, r, out, scratch);
    }
    return out;
  }
  /// What the filters make of a push of one newton in the first sample, on pattern q: `samples` of it.
  std::vector<double> play(const std::vector<double>& table, int q, int samples) {
    std::vector<double> pattern(24, 0.0);
    pattern[static_cast<std::size_t>(q)] = 1.0;
    const std::vector<int> run{0, 1};
    MicFilters::Spec s;
    s.plan = &plan, s.inputs = 1, s.points = 1, s.pattern = pattern, s.run = run, s.mics = 1, s.tables = 2;
    memory.emplace_back(MicFilters::required_bytes(s));
    MicFilters filters;
    REQUIRE(filters.init(memory.back(), s) == Status::ok);
    const int t = filters.borrow();
    std::copy(table.begin(), table.end(), filters.numbers(t));
    filters.hand_over(t, 0, 0.0, 0);
    // The filters fade in over 20 ms and more, so the push comes when they are there.
    const int before = (static_cast<int>(plan.layer(3).size) / plan.tick() + 1) * plan.tick();
    std::vector<double> out;
    double y = 0.0;
    double* const to[1] = {&y};
    for (int n = 0; n < before + samples; ++n) {
      const double x = n == before ? 1.0 : 0.0;
      filters.put(&x);
      filters.take(to, 1);
      if (n >= before) out.push_back(y);
      if (filters.full()) filters.begin(), filters.run();
    }
    return out;
  }
  std::deque<HeapArena> memory;
  std::vector<std::byte> file;
  ModeTable board;
  MicPlan plan;
  MicTables tables;
};

}  // namespace

// A push through the filters against the tones themselves, for 0.6 s: through all four layers. Measured
// against the loudest sample: 4e-5 off at 44.1 kHz, where the response is read between its samples, and 1e-5
// at 48 kHz. After 0.2 s only the last layer is left, which comes from the modes: 5e-6 of what is still loud
// then (25 December 2026).
TEST_CASE("the filters give back the response", "[mic_tables]") {
  const Sound sound;
  for (const double rate : {44100.0, 48000.0, 88200.0, 96000.0}) {
    CAPTURE(rate);
    Made m(rate, sound.modes);
    std::vector<Complex> ringing;
    for (const Tone& t : sound.low) ringing.push_back(t.a);
    const std::vector<double> table = m.make([&](int q, double t) { return sound.at(q, t); }, ringing);
    for (const int q : {0, 5}) {
      const int samples = static_cast<int>(0.6 * rate);
      const std::vector<double> is = m.play(table, q, samples);
      double wrong = 0.0, most = 0.0, late_wrong = 0.0, late_most = 0.0;
      for (int n = 0; n < samples; ++n) {
        const double t = (n - m.tables.onset() - GlidingDelay::kBehind) / rate;  // after the first sound
        const double right = kMicRate / rate * sound.at(q, t);  // for one of the plan's samples
        REQUIRE(std::isfinite(is[static_cast<std::size_t>(n)]));
        const double off = std::abs(is[static_cast<std::size_t>(n)] - right);
        wrong = std::max(wrong, off), most = std::max(most, std::abs(right));
        if (t > 0.2) late_wrong = std::max(late_wrong, off), late_most = std::max(late_most, std::abs(right));
      }
      CHECK(wrong < 1e-4 * most);
      CHECK(late_wrong < 2e-5 * late_most);
    }
    CHECK(m.tables.onset() == m.plan.start() + 8 * (rate > 64000.0 ? 2 : 1));
  }
}

// A tone that does not die away as the plan expects is cut off by the bands' edges. Then it has to go out
// softly: a click would have sound at frequencies where the tone has none. Measured: 6e-6 of the tone, more
// than 2.5 kHz away from it (25 December 2026).
TEST_CASE("a part ends smoothly above the next one's band", "[mic_tables]") {
  const MadeModes modes({100.0}, {6.3}, kPatterns, 53);
  Made m(48000.0, modes);
  const std::vector<double> table = m.make(
      [](int q, double t) {
        return q == 0 ? std::sin(2.0 * kPi * 5000.0 * t) * (1.0 - std::exp(-t / 0.002)) : 0.0;
      },
      {Complex(0.0)});
  constexpr int kSize = 16384;
  const std::vector<double> y = m.play(table, 0, kSize);
  HeapArena memory(bdsm::output::RealFft<double>::required_bytes(kSize));
  bdsm::output::RealFft<double> fft;
  REQUIRE(fft.init(memory, kSize) == Status::ok);
  std::vector<double> x(8 * kSize), re(8 * (kSize / 2 + 1)), im(re), work(fft.work());
  for (std::size_t n = 0; n < kSize; ++n)  // from the time on when the tone stands, under a window
    x[8 * n] =
        y[n] * (n < 900 ? 0.0 : std::pow(std::sin(kPi * static_cast<double>(n - 900) / (kSize - 900)), 2));
  fft.forward(x.data(), re.data(), im.data(), work.data());
  double tone = 0.0, elsewhere = 0.0;
  for (std::size_t k = 0; k <= kSize / 2; ++k) {
    const double hz = 48000.0 * static_cast<double>(k) / kSize, size = std::hypot(re[8 * k], im[8 * k]);
    if (std::abs(hz - 5000.0) < 500.0) tone = std::max(tone, size);
    if (std::abs(hz - 5000.0) > 2500.0) elsewhere = std::max(elsewhere, size);
  }
  CHECK(tone > 0.0);
  CHECK(elsewhere < 3e-5 * tone);
}

// The parts backwards give the same bits, and no number of the table is left unwritten: it begins as numbers
// that are none.
TEST_CASE("parts in any order", "[mic_tables]") {
  const Sound sound;
  Made m(44100.0, sound.modes);
  std::vector<Complex> ringing;
  for (const Tone& t : sound.low) ringing.push_back(t.a);
  const auto h = [&](int q, double t) { return sound.at(q, t); };
  const std::vector<double> one = m.make(h, ringing),
                            other = m.make(h, ringing, [](int i, int n) { return n - 1 - i; });
  bool same = true, written = true;
  for (std::size_t i = 0; i < one.size(); ++i)
    same = same && one[i] == other[i], written = written && std::isfinite(one[i]);
  CHECK(same);
  CHECK(written);
}

// A plan that was never made, modes that are not there, and an arena that is too small.
TEST_CASE("tables without a plan or modes are refused", "[mic_tables]") {
  const Sound sound;
  Made m(48000.0, sound.modes);
  const MicModes modes(m.board);
  MicTables tables;
  HeapArena small(MicTables::required_bytes(m.plan, modes) - 64);
  CHECK(tables.init(small, MicPlan{}, modes) == Status::invalid_argument);
  CHECK(tables.init(small, m.plan, MicModes(ModeTable{})) == Status::invalid_argument);
  CHECK(tables.init(small, m.plan, modes) == Status::out_of_memory);
}
