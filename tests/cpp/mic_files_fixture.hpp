#pragma once
// -- Tests / microphone files: small files for the builder, whose numbers a test knows ----------------------
// OBJECT:    the two files that the builder of the microphones' tables reads, made up in memory: a board with
//            a few waves, modes and patterns, and the air round it with a few sources. MadeBand, MadeModes
//            and MadeGrid are their parts, MadeFiles both files of one small piano.
// INVARIANT: the arrays have the names, shapes and orders of the files that tools/bdsmtools/mics makes; every
//            number that a test needs for its own calculation can be asked for in true units.
// ENFORCED:  test: MicBand::missing() and MicLow::missing() pass every file made here (test_mic_band.cpp,
//            test_mic_low.cpp).
// SEE:       made_table.hpp (the container); mic_band.hpp and mic_low.hpp (what the numbers mean).
//
// Why made up. The piano's own files have hundreds of megabytes, and what they give is only known from a long
// calculation. Here a pattern of the bridges answers to a handful of waves by numbers drawn at random, so a
// test can work out in a few lines what a microphone must hear.
//
// The pulls along the strings. A file may have patterns for these too, in arrays of their own
// (mic_pulls.hpp). MadeFiles makes the same piano with them, without them, and one whose only patterns they
// are: so a test can ask whether either kind sounds as if it were alone.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "bdsm/output/mic_kernels.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_table.hpp"
#include "mic_walls_fixture.hpp"

namespace mic_fixture {

/// Random numbers, the same ones in every run.
class Dice {
 public:
  explicit Dice(std::uint32_t start) : engine_(start) {}
  /// A number from 0 to 1.
  double part() { return static_cast<double>(engine_()) / 4294967296.0; }
  /// A number from a to b.
  double between(double a, double b) { return a + (b - a) * part(); }
  /// A whole number from a to b.
  int whole(int a, int b) { return a + static_cast<int>(engine_() % static_cast<std::uint32_t>(b - a + 1)); }

 private:
  std::mt19937 engine_;
};

/// The bytes of whole numbers of type I, as an array of a file has them.
template <class I>
std::vector<std::uint8_t> raw(const std::vector<I>& x) {
  std::vector<std::uint8_t> out(x.size() * sizeof(I));
  if (!x.empty()) std::memcpy(out.data(), x.data(), out.size());
  return out;
}

/// One band of the board's answers above 1.7 kHz: numbers for a few waves in every group of frequencies.
struct MadeBand {
  static constexpr int kGroup = 16;  ///< frequencies that share a choice of waves

  int number = 0;                                ///< 0, 1 or 2
  double window_s = 0.0;                         ///< as tools/bdsmtools/mics/bands.py has them
  std::array<double, 4> edge_hz{};               ///< between which the band fades in and out
  int first = 0, frequencies = 0, patterns = 0;  ///< the number of the first frequency; how many of each
  std::vector<std::vector<std::array<int, 2>>> waves;  ///< for each group: half waves along and across
  std::vector<std::int8_t> bytes;                      ///< [group][frequency][tile][wave]{16, 16}
  std::vector<double> step, power;                     ///< [group][frequency][wave]
  std::vector<std::size_t> entry;                      ///< [group]: where its steps begin

  /// What wave n brings pattern q at a frequency [Hz].
  using Answer = std::function<std::complex<double>(int q, int n, double hz)>;

  /// `count` waves in each group, or the one that is given; `count_patterns` a multiple of 16. The answers
  /// are drawn at random, another one at each frequency.
  MadeBand(int number_, int count_patterns, int count, std::uint32_t start, std::array<int, 2> only = {0, 0})
      : MadeBand(number_, count_patterns) {
    const std::array<int, 2> most[3] = {{54, 52}, {87, 87}, {102, 115}};
    const auto b = static_cast<std::size_t>(number);
    Dice dice(start);
    for (int f = 0; f < frequencies; f += kGroup) {
      std::vector<std::array<int, 2>> group;
      while (static_cast<int>(group.size()) < count) {
        const std::array<int, 2> w =
            only[0] > 0 ? only : std::array<int, 2>{dice.whole(1, most[b][0]), dice.whole(1, most[b][1])};
        if (only[0] > 0 || std::find(group.begin(), group.end(), w) == group.end()) group.push_back(w);
      }
      entry.push_back(step.size());
      const auto n = static_cast<std::size_t>(count),
                 its = static_cast<std::size_t>(std::min(kGroup, frequencies - f));
      const std::size_t from = bytes.size();
      bytes.resize(from + its * n * static_cast<std::size_t>(2 * patterns));
      for (std::size_t i = from; i < bytes.size(); ++i)
        bytes[i] = static_cast<std::int8_t>(dice.whole(-127, 127));
      for (std::size_t i = 0; i < its * n; ++i) step.push_back(1e-3 * dice.between(0.5, 2.0));
      waves.push_back(group);
    }
    measure();
  }
  /// The same waves at all frequencies, and answers that follow a formula. `after_grid`: band 1 begins where
  /// the high grid ends, and not where band 0 does.
  MadeBand(int number_, int count_patterns, const std::vector<std::array<int, 2>>& its_waves,
           const Answer& formula, bool after_grid = false)
      : MadeBand(number_, count_patterns, after_grid) {
    for (int f = 0; f < frequencies; f += kGroup) {
      entry.push_back(step.size());
      waves.push_back(its_waves);
      const int count = static_cast<int>(its_waves.size()), its = std::min(kGroup, frequencies - f);
      for (int i = 0; i < its; ++i) {
        std::vector<double> most(its_waves.size(), 1e-30);  // the largest part in each column
        for (int n = 0; n < count; ++n)
          for (int q = 0; q < patterns; ++q) {
            const std::complex<double> x = formula(q, n, hz(f + i));
            most[static_cast<std::size_t>(n)] =
                std::max({most[static_cast<std::size_t>(n)], std::abs(x.real()), std::abs(x.imag())});
          }
        for (const double m : most) step.push_back(m / 127.0);
        for (int t = 0; t < patterns / 16; ++t)
          for (int n = 0; n < count; ++n)
            for (int part = 0; part < 2; ++part)
              for (int q = 16 * t; q < 16 * t + 16; ++q) {
                const std::complex<double> x =
                    formula(q, n, hz(f + i)) / (most[static_cast<std::size_t>(n)] / 127.0);
                bytes.push_back(static_cast<std::int8_t>(std::lround(part == 0 ? x.real() : x.imag())));
              }
      }
    }
    measure();
  }
  /// Only its first groups of frequencies, with an end of its own [Hz].
  void keep(int groups, double out_hz, double end_hz) {
    frequencies = groups * kGroup, edge_hz[2] = out_hz, edge_hz[3] = end_hz;
    const auto g = static_cast<std::size_t>(groups);
    const std::size_t entries = entry[g];
    waves.resize(g), entry.resize(g);
    step.resize(entries), power.resize(entries),
        bytes.resize(entries * static_cast<std::size_t>(2 * patterns));
  }
  /// The waves of frequency f.
  [[nodiscard]] const std::vector<std::array<int, 2>>& at(int f) const {
    return waves[static_cast<std::size_t>(f / kGroup)];
  }
  /// What wave n of its group brings pattern q at frequency f, in true units.
  [[nodiscard]] std::complex<double> answer(int q, int f, int n) const {
    const auto g = static_cast<std::size_t>(f / kGroup);
    const std::size_t count = waves[g].size(), tiles = static_cast<std::size_t>(patterns / 16);
    const std::size_t before = 32 * tiles * entry[g];  // bytes of the groups before
    const std::size_t place =
        before +
        ((static_cast<std::size_t>(f % kGroup) * tiles + static_cast<std::size_t>(q / 16)) * count +
         static_cast<std::size_t>(n)) *
            32 +
        static_cast<std::size_t>(q % 16);
    const double s =
        step[entry[g] + static_cast<std::size_t>(f % kGroup) * count + static_cast<std::size_t>(n)];
    return {s * bytes[place], s * bytes[place + 16]};
  }
  /// Frequency f [Hz].
  [[nodiscard]] double hz(int f) const { return (first + f) / window_s; }
  /// How much of the sound at `hz` is the band's: its neighbors have the rest.
  [[nodiscard]] double fade(double f) const {
    const auto up = [&](double a, double b) {
      const double x = std::clamp(std::log(f / a) / std::log(b / a), 0.0, 1.0);
      return 0.5 - 0.5 * std::cos(3.14159265358979323846 * x);
    };
    return up(edge_hz[0], edge_hz[1]) * (1.0 - up(edge_hz[2], edge_hz[3]));
  }
  /// Its arrays, into the board's file.
  void put(bdsmtest::MadeTable& t) const {
    const std::string name = "band" + std::to_string(number) + ".";
    t.numbers(name + "window_s", 1, 1, {window_s});
    t.numbers(name + "edge_hz", 4, 1, {edge_hz[0], edge_hz[1], edge_hz[2], edge_hz[3]});
    t.numbers(name + "first", 1, 1, {static_cast<double>(first)});
    t.numbers(name + "frequencies", 1, 1, {static_cast<double>(frequencies)});
    put_answers(t, "");
  }
  /// Only what belongs to its patterns, into the file of a band with the same frequencies. `before`: what
  /// stands before the names, "along_" for the patterns along the strings.
  void put_answers(bdsmtest::MadeTable& t, const std::string& before) const {
    const std::string name = "band" + std::to_string(number) + "." + before;
    std::vector<double> counts;
    std::vector<std::uint8_t> pairs;
    for (const auto& group : waves) {
      counts.push_back(static_cast<double>(group.size()));
      for (const auto& w : group)
        pairs.push_back(static_cast<std::uint8_t>(w[0])), pairs.push_back(static_cast<std::uint8_t>(w[1]));
    }
    t.numbers(name + "patterns", 1, 1, {static_cast<double>(patterns)});
    t.numbers(name + "functions", counts.size(), 1, counts);
    t.bytes(name + "function", pairs);
    t.bytes(name + "answer", raw(bytes));
    t.numbers(name + "step", step.size(), 1, step);
    t.numbers(name + "power", power.size(), 1, power);
  }

 private:
  /// The lengths that tools/bdsmtools/mics/bands.py has.
  MadeBand(int number_, int count_patterns, bool after_grid = false)
      : number(number_), patterns(count_patterns) {
    const double windows[3] = {1024.0 / 24000.0, 1536.0 / 48000.0, 1024.0 / 48000.0};
    const std::array<double, 4> edges[3] = {
        {1706.0, 2100.0, 3700.0, 4200.0},
        {after_grid ? 4200.0 : 3700.0, after_grid ? 4700.0 : 4200.0, 7400.0, 8200.0},
        {7400.0, 8200.0, 12880.0, 14000.0}};
    const auto b = static_cast<std::size_t>(number);
    window_s = windows[b], edge_hz = edges[b];
    first = 2 * static_cast<int>(std::floor(edge_hz[0] * window_s / 2.0));
    frequencies = static_cast<int>(std::floor(edge_hz[3] * window_s)) + 1 - first;
  }
  /// Each column's power, from its numbers.
  void measure() {
    for (int f = 0; f < frequencies; ++f)
      for (int n = 0; n < static_cast<int>(at(f).size()); ++n) {
        double sum = 0.0;
        for (int q = 0; q < patterns; ++q) sum += std::norm(answer(q, f, n));
        power.push_back(sum);
      }
  }
};

/// A complex matrix in 16 bits as the air's file has it, [block of 8 rows][column]{8, 8}, and what 1 is worth
/// in each block.
struct MadeBlocks {
  std::vector<std::int16_t> numbers;
  std::vector<double> step;

  /// Adds a matrix of `rows` rows and `columns` columns whose entries `at` gives.
  template <class At>
  void add(int rows, int columns, At&& at) {
    for (int b = 0; 8 * b < rows; ++b) {
      double most = 0.0;
      const auto entry = [&](int r, int c) {
        return r < rows ? std::complex<double>(at(r, c)) : std::complex<double>(0.0);
      };
      for (int r = 8 * b; r < 8 * b + 8; ++r)
        for (int c = 0; c < columns; ++c)
          most = std::max({most, std::abs(entry(r, c).real()), std::abs(entry(r, c).imag())});
      const double one = most > 0.0 ? most / 32767.0 : 1.0;
      step.push_back(one);
      for (int c = 0; c < columns; ++c) {
        for (int r = 8 * b; r < 8 * b + 8; ++r)
          numbers.push_back(static_cast<std::int16_t>(std::lround(entry(r, c).real() / one)));
        for (int r = 8 * b; r < 8 * b + 8; ++r)
          numbers.push_back(static_cast<std::int16_t>(std::lround(entry(r, c).imag() / one)));
      }
    }
  }
};

/// The board's lower modes, made up: random patterns, and the frequencies and decays that are given.
struct MadeModes {
  std::vector<double> decay_per_s, angular_per_s;  ///< of each mode, the frequencies rising
  int patterns = 0;                                ///< a multiple of 8
  std::vector<double> moves;                       ///< [mode][pattern]

  MadeModes(std::vector<double> hz, std::vector<double> decay, int count_patterns, std::uint32_t start)
      : decay_per_s(std::move(decay)), patterns(count_patterns) {
    for (const double f : hz) angular_per_s.push_back(2.0 * 3.14159265358979323846 * f);
    Dice dice(start);
    for (std::size_t i = 0; i < hz.size() * static_cast<std::size_t>(patterns); ++i)
      moves.push_back(dice.between(-1.0, 1.0));
  }
  [[nodiscard]] int modes() const { return static_cast<int>(decay_per_s.size()); }
  /// How far a unit of mode m moves pattern q.
  [[nodiscard]] double move(int m, int q) const { return moves[static_cast<std::size_t>(m * patterns + q)]; }
  /// The acceleration that mode m answers a unit force with at `hz`.
  [[nodiscard]] std::complex<double> response(int m, double hz) const {
    const auto i = static_cast<std::size_t>(m);
    const std::complex<double> iw(0.0, 2.0 * 3.14159265358979323846 * hz),
        pole(-decay_per_s[i], angular_per_s[i]);
    return iw * iw / ((iw - pole) * (iw - std::conj(pole)));
  }
  /// Its arrays, into the board's file.
  void put(bdsmtest::MadeTable& t) const {
    t.numbers("mode.decay_per_s", decay_per_s.size(), 1, decay_per_s);
    t.numbers("mode.angular_per_s", angular_per_s.size(), 1, angular_per_s);
    put_moves(t, "mode.pattern");
  }
  /// Only how they move their patterns, into the file of the same modes: "mode.along" for the patterns along
  /// the strings.
  void put_moves(bdsmtest::MadeTable& t, const std::string& name) const {
    t.numbers(name, decay_per_s.size(), static_cast<std::size_t>(patterns), moves);
  }
};

/// One grid of the solved air with a few sources: what they give a channel, what a channel drives, and what
/// it does to the patterns at once, drawn at random but following one formula at all frequencies, so that a
/// test can ask for any frequency between those of the grid.
struct MadeGrid {
  int number = 0;                   ///< 0: the fine one, 1: the wide one, 2: the high one
  double step_hz = 0.0;             ///< from one frequency to the next
  std::array<double, 4> edge_hz{};  ///< between which it fades in and out; the fine one begins at zero
  int first = 0, frequencies = 0;   ///< the number of the first frequency; how many
  int sources = 0, channels = 0;    ///< how many
  int first_mode = 0, modes = 0;    ///< that this grid steps
  int patterns = 0;                 ///< a multiple of 8
  int set = 0;                      ///< the number of its set of sources
  double floor_m = -0.78, loss_per_m = 0.1;
  std::vector<double> source;                  ///< [source][6]
  std::vector<std::complex<double>> strength;  ///< [channel][source]
  std::vector<std::complex<double>> drive;     ///< [mode][channel]
  std::vector<std::complex<double>> rest;      ///< [pattern][channel], times stiff(hz)
  // The patterns along the strings, if there are any:
  int along_patterns = 0;  ///< a multiple of 8
  int along_channels = 0;  ///< channels that only they have; 0: they share the grid's
  std::vector<std::complex<double>> along_strength;  ///< [channel][source]: of these
  std::vector<std::complex<double>> along_rest;      ///< [pattern][channel], times stiff(hz)

  /// `to_high`: the wide grid ends where the high one begins, and not where the lowest band does.
  MadeGrid(int number_, const MadeModes& board, int first_mode_, int modes_, int sources_, int channels_,
           std::uint32_t start, bool to_high = false)
      : number(number_),
        step_hz(number_ == 0 ? 6.25 : 12.5),
        sources(sources_),
        channels(channels_),
        first_mode(first_mode_),
        modes(modes_),
        patterns(board.patterns),
        set(number_) {
    const std::array<double, 4> edges[3] = {
        {0.0, 0.0, 500.0, 600.0},
        {500.0, 600.0, to_high ? 1500.0 : 1706.0, to_high ? 1700.0 : 2100.0},
        {1500.0, 1700.0, 4200.0, 4700.0}};
    edge_hz = edges[static_cast<std::size_t>(number)];
    // All frequencies at which it has a share.
    first = static_cast<int>(std::floor(edge_hz[0] / step_hz)) + 1;
    frequencies = static_cast<int>(std::ceil(edge_hz[3] / step_hz)) - first;
    Dice dice(start);
    const auto any = [&] { return std::complex<double>(dice.between(-1.0, 1.0), dice.between(-1.0, 1.0)); };
    for (int s = 0; s < sources; ++s) {
      const double x = dice.between(-1.0, 1.0), y = dice.between(-1.0, 1.0), z = dice.between(0.2, 1.0),
                   n = std::sqrt(x * x + y * y + z * z);
      source.insert(source.end(), {dice.between(0.1, 2.0), dice.between(0.1, 1.4), dice.between(-0.1, 0.1),
                                   x / n, y / n, z / n});
    }
    for (int i = 0; i < channels * sources; ++i) strength.push_back(any());
    for (int i = 0; i < modes * channels; ++i) drive.push_back(any());
    for (int i = 0; i < patterns * channels; ++i) rest.push_back(any());
  }
  /// Gives it patterns along the strings, with `own` channels for themselves or, if that is 0, with its own.
  void add_along(int count_patterns, int own, std::uint32_t start) {
    along_patterns = count_patterns, along_channels = own;
    Dice dice(start);
    const auto any = [&] { return std::complex<double>(dice.between(-1.0, 1.0), dice.between(-1.0, 1.0)); };
    for (int i = 0; i < own * sources; ++i) along_strength.push_back(any());
    for (int i = 0; i < count_patterns * (own > 0 ? own : channels); ++i) along_rest.push_back(any());
  }
  /// The same air for a board that has no other patterns than those along the strings. A grid that steps
  /// modes must not have channels apart for this: its modes are driven by the grid's own.
  [[nodiscard]] MadeGrid only_along() const {
    MadeGrid g = *this;
    g.patterns = along_patterns, g.rest = along_rest;
    if (along_channels > 0) g.channels = along_channels, g.strength = along_strength;
    g.along_patterns = 0;
    return g;
  }
  /// How strongly the higher modes answer at `hz`: far below its own frequency a mode is a spring, whose
  /// acceleration grows with the square of the frequency. In the other grids it is left out.
  [[nodiscard]] double stiff(double hz) const { return number == 0 ? hz * hz / 9e4 : 1.0; }
  /// How much of the sound at `hz` is this grid's.
  [[nodiscard]] double share(double hz) const {
    const auto up = [&](double a, double b) {
      const double x = std::clamp(std::log(std::max(hz, 1e-9) / a) / std::log(b / a), 0.0, 1.0);
      return 0.5 - 0.5 * std::cos(3.14159265358979323846 * x);
    };
    return (number == 0 ? 1.0 : up(edge_hz[0], edge_hz[1])) * (1.0 - up(edge_hz[2], edge_hz[3]));
  }
  /// Its arrays, into the air's file.
  void put(bdsmtest::MadeTable& t) const {
    const std::string name = "air" + std::to_string(number) + ".";
    const auto count = static_cast<std::size_t>(frequencies);
    std::vector<double> numbers, wave, shares;
    MadeBlocks u, v, r, along_u, along_r;
    const int theirs = along_channels > 0 ? along_channels : channels;
    for (int f = 0; f < frequencies; ++f) {
      const double hz = (first + f) * step_hz;
      numbers.push_back(first + f);
      wave.push_back(2.0 * 3.14159265358979323846 * hz / 343.0), wave.push_back(loss_per_m);
      shares.push_back(share(hz));
      u.add(channels, sources,
            [&](int c, int s) { return strength[static_cast<std::size_t>(c * sources + s)]; });
      v.add(modes, channels, [&](int m, int c) { return drive[static_cast<std::size_t>(m * channels + c)]; });
      r.add(patterns, channels,
            [&](int q, int c) { return stiff(hz) * rest[static_cast<std::size_t>(q * channels + c)]; });
      along_u.add(along_channels, sources,
                  [&](int c, int s) { return along_strength[static_cast<std::size_t>(c * sources + s)]; });
      along_r.add(along_patterns, theirs, [&](int q, int c) {
        return stiff(hz) * along_rest[static_cast<std::size_t>(q * theirs + c)];
      });
    }
    t.numbers("air.floor_m", 1, 1, {floor_m});
    t.numbers("source" + std::to_string(set), static_cast<std::size_t>(sources), 6, source);
    t.numbers(name + "step_hz", 1, 1, {step_hz});
    t.numbers(name + "frequency", count, 1, numbers);
    t.numbers(name + "wave", count, 2, wave);
    t.numbers(name + "share", count, 1, shares);
    t.numbers(name + "modes", 2, 1, {static_cast<double>(first_mode), static_cast<double>(modes)});
    t.numbers(name + "set", count, 1, std::vector<double>(count, set));
    t.numbers(name + "channels", count, 1, std::vector<double>(count, channels));
    t.bytes(name + "strength", raw(u.numbers)), t.numbers(name + "strength_step", u.step.size(), 1, u.step);
    if (modes > 0)
      t.bytes(name + "mode", raw(v.numbers)), t.numbers(name + "mode_step", v.step.size(), 1, v.step);
    t.bytes(name + "rest", raw(r.numbers)), t.numbers(name + "rest_step", r.step.size(), 1, r.step);
    if (along_patterns == 0) return;
    t.bytes(name + "along_rest", raw(along_r.numbers));
    t.numbers(name + "along_rest_step", along_r.step.size(), 1, along_r.step);
    if (along_channels == 0) return;
    t.numbers(name + "along_channels", count, 1, std::vector<double>(count, along_channels));
    t.bytes(name + "along_strength", raw(along_u.numbers));
    t.numbers(name + "along_strength_step", along_u.step.size(), 1, along_u.step);
  }
};

/// Both files of a small piano that sounds as real ones do in one respect: everything dies away by two
/// percent of its energy in each radian or more. Twelve modes ring below 1.4 kHz; above 1.7 kHz ten waves of
/// the board answer in smooth resonances, the same ones in all bands.
///
/// `bent`: a piano whose board has a bent side. Its sound comes from three grids and the two upper bands.
///
/// `along`: what the files know of the pulls along the strings, whose numbers are drawn apart, so that all
/// others stay the same.
struct MadeFiles {
  /// Nothing; as much as the tool writes; or nothing else: patterns along the strings in the others' places.
  enum class Along : std::uint8_t { none, too, only };

  explicit MadeFiles(std::uint32_t start = 61, bool bent = false, Along along = Along::none)
      : walls(bent ? bent_piano() : box_piano()), modes(tones(), decays(), 40, start) {
    Dice dice(start + 1);
    std::vector<std::array<int, 2>> waves;
    for (int n = 0; n < 10; ++n) waves.push_back({dice.whole(1, 50), dice.whole(1, 50)});
    std::vector<std::complex<double>> size;  // [wave][pattern]
    std::vector<double> tone;                // [wave]: where it answers most [Hz]
    for (std::size_t n = 0; n < waves.size(); ++n) {
      tone.push_back(1800.0 * std::pow(1.22, static_cast<double>(n)));  // to 10.8 kHz
      for (int q = 0; q < 48; ++q) size.emplace_back(dice.between(-4.0, 4.0), 0.0);
    }
    const auto answer = [=](int q, int n, double hz) {
      const double at = tone[static_cast<std::size_t>(n)];
      const std::complex<double> iw(0.0, hz / at), pole(-0.0125, 1.0);  // eta 0.025
      return size[static_cast<std::size_t>(48 * n + q)] * iw * iw / ((iw - pole) * (iw - std::conj(pole)));
    };
    for (int b = bent ? 1 : 0; b < 3; ++b) bands.emplace_back(b, b == 0 ? 32 : 48, waves, answer, bent);
    grids.emplace_back(0, modes, 0, 7, 9, 5, start + 2);
    grids.emplace_back(1, modes, 5, 7, 13, 11, start + 3, bent);
    grids[1].set = 3;  // any numbers will do
    if (bent) grids.emplace_back(2, modes, 0, 0, 10, 14, start + 4);
    if (along != Along::none) add_along(waves, answer, start + 5);
    if (along == Along::only) {
      modes = along_modes[0], bands = along_bands;
      for (MadeGrid& g : grids) g = g.only_along();
    }

    const std::vector<std::uint8_t> which(32, static_cast<std::uint8_t>(start));
    for (bdsmtest::MadeTable* const t : {&board, &air}) {
      t->numbers("microphones.version", 1, 1, {1.0});
      t->bytes("microphones.board", which);
      t->numbers("board.size_m", 2, 1, {kBoardLong, kBoardWide});
    }
    const std::vector<double> layers{48, 48, 32, 16}, along_layers{32, 16, 16, 8};
    board.numbers("layer.patterns", 4, 1, along == Along::only ? along_layers : layers);
    modes.put(board);
    for (const MadeBand& b : bands) b.put(board);
    if (along == Along::too) {
      board.numbers("along.layers", 4, 1, along_layers);
      along_modes[0].put_moves(board, "mode.along");
      for (const MadeBand& b : along_bands) b.put_answers(board, "along_");
    }
    air.numbers("air.sound_m_s", 1, 1, {343.0});
    air.numbers("air.absorb_per_m", 1, 1, {0.02});
    air.numbers("wall.corner", walls.corner.size() / 9, 9, walls.corner);
    if (bent) {
      board.numbers("board.outline_m", walls.line.size() / 2, 2, walls.line);
      air.numbers("wall.cut", walls.cut.size(), 1, walls.cut);
      air.numbers("outline.corner", walls.polygon.size() / 2, 2, walls.polygon);
      air.numbers("outline.corners", walls.corners.size(), 1, walls.corners);
      air.numbers("outline.bites", 1, 1, {static_cast<double>(walls.bites)});
    }
    for (const MadeGrid& g : grids) g.put(air);
    // One kind of microphone, whose two curves are flat: a cardioid. The others are missing.
    std::size_t frequencies = 0;
    for (const MadeBand& b : bands) frequencies += static_cast<std::size_t>(b.frequencies);
    for (const MadeGrid& g : grids) frequencies += static_cast<std::size_t>(g.frequencies);
    std::vector<double> curves;
    for (std::size_t f = 0; f < frequencies; ++f) curves.insert(curves.end(), {0.5, 0.0, 0.5, 0.0});
    air.numbers("kind.small_cardioid", frequencies, 4, curves);
  }
  MadeWalls walls;
  MadeModes modes;
  std::vector<MadeBand> bands;         ///< those that are there
  std::vector<MadeGrid> grids;         ///< the same
  std::vector<MadeModes> along_modes;  ///< the modes with their patterns along the strings; or none
  std::vector<MadeBand> along_bands;   ///< the bands with these; or none
  bdsmtest::MadeTable board, air;

 private:
  /// The patterns along the strings: 24 in the modes and the grids, 32 in the bands and 16 in the lowest one.
  /// They answer to waves of the others and to some that only they have. In the grid without modes they have
  /// channels of their own.
  template <class Answer>
  void add_along(const std::vector<std::array<int, 2>>& others, const Answer& others_answer,
                 std::uint32_t start) {
    along_modes.emplace_back(tones(), decays(), 24, start);
    Dice dice(start + 1);
    std::vector<std::array<int, 2>> waves(others.begin(), others.begin() + 4);
    for (int n = 0; n < 5; ++n) waves.push_back({dice.whole(1, 50), dice.whole(1, 50)});
    const auto answer = [=](int q, int n, double hz) { return others_answer(47 - q, 9 - n, hz); };
    for (const MadeBand& b : bands)
      along_bands.emplace_back(b.number, b.number == 0 ? 16 : 32, waves, answer, grids.size() == 3);
    for (MadeGrid& g : grids) g.add_along(24, g.modes == 0 ? 9 : 0, start + 2);
  }
  static std::vector<double> tones() {
    std::vector<double> hz;
    for (int m = 0; m < 12; ++m) hz.push_back(52.0 * std::pow(1.34, m));  // to 1,300 Hz
    return hz;
  }
  static std::vector<double> decays() {
    std::vector<double> out;
    for (const double hz : tones()) out.push_back(0.021 * 3.14159265358979323846 * hz);
    return out;
  }
};

/// Both files as an engine has them: bytes in memory, opened.
struct Files {
  explicit Files(const MadeFiles& made) : board_bytes(made.board.file()), air_bytes(made.air.file()) {
    ok = board.open(board_bytes) == bdsm::Status::ok && air.open(air_bytes) == bdsm::Status::ok;
  }
  std::vector<std::byte> board_bytes, air_bytes;
  bdsm::ModeTable board, air;
  bool ok = false;  ///< both could be opened: for the test to ask
};

}  // namespace mic_fixture
