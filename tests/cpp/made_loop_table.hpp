#pragma once
// -- Tests / made block tables: a soundboard in blocks of any size, its numbers made up ---------------------
// OBJECT:    a block table (tables/loop_table.hpp) of a chosen size, filled at random (MadeLoop).
// INVARIANT: every array has the name and shape that bdsmtools.blocks writes; matrices that must be their own
//            mirror images are, and numbers that are played as floats lose nothing as floats. The states of
//            the modes and of the spring die away. Otherwise nothing fits together: such a board is no board,
//            and nothing here says that it gives no energy.
// ENFORCED:  test: test_block_board.cpp opens every table that is made here with LoopTable::open, which looks
//            at all of this, and plays it beside the plain board.
// SEE:       tables/loop_table.hpp (what the arrays mean); small_block_board.hpp (small boards that are
//            boards, and where energy counts); made_live_board.hpp (the same idea for the live board).
//
// What it is for. The boards in small_block_board.hpp are physics, and small: 8 points or 24, two directions,
// 14 modes a copy. A computed board has 176 points and 4,600 modes, and the loops that play it take them in
// panels, tiles, pieces and strips, with something left over at every end. For a test of that, the numbers
// only have to differ from each other, so that no row, pattern or mode can be mixed up with another without a
// change in what comes out. And for a benchmark only the sizes count (MadeLoop::grand).
//
// How large the numbers are. A force of some newtons is to move a row by some tenths of a meter a second, as
// on a piano; that a push within the block moves the points against its direction by less than they resist it
// keeps the loop with the strings solvable. Through the modes the weights are divided by the roots of how
// many numbers are added up on the way, so a large board moves about as much as a small one.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/tables/loop_table.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_table.hpp"
#include "test_util.hpp"

namespace bdsmtest {

/// A made block table (the overview), open.
class MadeLoop {
 public:
  /// A band to make.
  struct Band {
    int patterns = 0;           ///< along the bridges
    int in_time = 6;            ///< of its narrow bands: 6 or 8
    std::vector<int> narrow{};  ///< the modes of each narrow band
  };
  /// What to make.
  struct Size {
    double rate_hz = 48000.0;    ///< the sample rate it is for
    int low_note = 60;           ///< the first key; the others follow it
    std::vector<int> strings{};  ///< how many each key has, 1 to 3
    int directions = 2;          ///< of a string's end
    int points = 0;              ///< a multiple of 8, and at least 4 for each direction
    int mics = 1;                ///< microphones
    std::vector<Band> bands{};   ///< and the bands
    /// By what factor all rows read and push the points less, and by its square how much less their own
    /// springs give. With 1e-2 real strings hardly feel the board, so they ring on by themselves, whatever it
    /// is.
    double coupling = 1.0;
  };

  /// The size of the Steinway B's board of 2026-12-27 with the tool's usual settings (design.py, `Spec`): 236
  /// strings, 176 points, and its 4,607 modes up to 16.2 kHz in 9 bands. (For 48 kHz.)
  static Size grand() {
    Size size;
    size.low_note = 21, size.points = 176, size.mics = 2;
    for (int key = 0; key < 88; ++key) size.strings.push_back(key < 8 ? 1 : key < 20 ? 2 : 3);
    size.bands = {{58, 8, {14, 28, 28, 27, 28, 32}},       {65, 8, {32, 35, 40, 39, 44, 45}},
                  {74, 6, {48, 47, 54, 53, 64, 62}},       {81, 6, {70, 66, 68, 75, 75, 79}},
                  {88, 6, {79, 83, 81, 83, 86, 88}},       {97, 6, {92, 96, 96, 104, 106, 107}},
                  {96, 6, {110, 116, 117, 123, 124, 124}}, {110, 6, {128, 126, 133, 129, 131, 140}},
                  {92, 6, {136, 140, 138, 142, 144, 152}}};
    return size;
  }

  std::vector<std::byte> file;                           ///< the table as a file would have it
  bdsm::ModeTable table;                                 ///< its arrays
  bdsm::LoopTable loop;                                  ///< and what they are for
  bdsm::Status status = bdsm::Status::invalid_argument;  ///< whether the reader took it

  /// A table of this size. The same seed gives the same numbers.
  explicit MadeLoop(const Size& size, std::uint64_t seed = 1) : rng_(seed), size_(size) {
    file = made();
    status = table.open(file);
    if (status == bdsm::Status::ok) status = loop.open(table);
  }
  MadeLoop(const MadeLoop&) = delete;
  MadeLoop& operator=(const MadeLoop&) = delete;

 private:
  using Numbers = std::vector<double>;
  static constexpr int K = bdsm::LoopTable::kBlock;         ///< samples in a block
  static constexpr int W = bdsm::LoopTable::kTimePatterns;  ///< a band's patterns in time
  static constexpr int Q = bdsm::LoopTable::kMostNarrow;    ///< room for a narrow band's

  /// i as an index.
  static std::size_t at(int i) { return static_cast<std::size_t>(i); }
  /// The square root of a count.
  static double root(int n) { return std::sqrt(static_cast<double>(n)); }

  /// A number between -scale and scale that is a float.
  double some(double scale) {
    const double x = std::uniform_real_distribution<double>(-1.0, 1.0)(rng_);
    return static_cast<double>(static_cast<float>(scale * x));
  }
  /// n of them.
  Numbers many(int n, double scale) {
    Numbers x(at(n));
    for (double& y : x) y = some(scale);
    return x;
  }
  /// n x n of them, their own mirror image, and `more` on the diagonal.
  Numbers mirrored(int n, double scale, double more) {
    Numbers x(at(n * n));
    for (int i = 0; i < n; ++i)
      for (int j = 0; j <= i; ++j) x[at(i * n + j)] = x[at(j * n + i)] = some(scale);
    for (int i = 0; i < n; ++i)
      x[at(i * n + i)] = static_cast<double>(static_cast<float>(more + x[at(i * n + i)]));
    return x;
  }
  /// rows x `columns` numbers in rows of `room`, zeros behind them.
  Numbers with_zeros(int rows, int columns, int room, double scale) {
    Numbers x(at(rows * room), 0.0);
    for (int i = 0; i < rows; ++i)
      for (int j = 0; j < columns; ++j) x[at(i * room + j)] = some(scale);
    return x;
  }
  /// A state that turns by this angle in a block and keeps this part of itself, row by row.
  static Numbers turned(double angle, double kept) {
    return {kept * std::cos(angle), kept * std::sin(angle), -kept * std::sin(angle), kept * std::cos(angle)};
  }
  /// x below what is there already.
  static void append(Numbers& to, const Numbers& x) { to.insert(to.end(), x.begin(), x.end()); }

  /// The strings, and what their rows read of the points: those of a direction share the points between them,
  /// from the bass on, and a row's four are not always neighbors.
  void strings_and_rows(MadeTable& out) {
    std::vector<std::uint8_t> note, unison, bridge, point;
    for (std::size_t key = 0; key < size_.strings.size(); ++key)
      for (int u = 0; u < size_.strings[key]; ++u) {
        note.push_back(static_cast<std::uint8_t>(size_.low_note + static_cast<int>(key)));
        unison.push_back(static_cast<std::uint8_t>(u));
        bridge.push_back(static_cast<std::uint8_t>(key < size_.strings.size() / 4 ? 0 : 1));
      }
    const int S = static_cast<int>(note.size()), D = size_.directions, each = size_.points / D;
    Numbers weight, own;
    for (int r = 0; r < S * D; ++r) {
      const int s = r % S, u = unison[at(s)], first = s - u;
      const int room = each - 4, start = r / S * each + room * s / std::max(1, S - 1);
      const int gap = s % 5 == 2 && room * s / std::max(1, S - 1) < room ? 1 : 0;
      for (int i = 0; i < 4; ++i) {
        point.push_back(static_cast<std::uint8_t>(start + i + (i == 3 ? gap : 0)));
        weight.push_back(size_.coupling * (0.3 + some(0.5)));
      }
      // The key's own springs, [this string][the string that is pushed], from three numbers for the pairs.
      for (int w = 0; w < 3; ++w) {
        const bool there = first + w < S && note[at(first + w)] == note[at(s)];
        const double gives = !there ? 0.0 : w == u ? 20000.0 + 1000.0 * u : 500.0 * (u + w + r / S);
        own.push_back(size_.coupling * size_.coupling * gives);
      }
    }
    out.bytes("string.note", note);
    out.bytes("string.unison", unison);
    out.bytes("string.bridge", bridge);
    out.numbers("string.arc_m", note.size(), 1, many(S, 1.0));
    out.bytes("row.point", at(S * D), 4, point);
    out.numbers("row.point_weight", at(S * D), 4, weight);
    out.numbers("row.own_spring", at(S * D), 3, own);
  }

  /// The bands with their patterns, and the modes in them; returns how many modes there are.
  int bands_and_modes(MadeTable& out) {
    const int P = size_.points, B = static_cast<int>(size_.bands.size());
    int N = 0, J = 0;
    for (const Band& band : size_.bands)
      for (const int modes : band.narrow) N += modes, ++J;
    Numbers first = {0.0}, narrow_first = {0.0}, patterns, mix_in, mix_out, freq, turn, decay, step, into,
            seen;
    std::vector<std::uint8_t> of, in_time;
    int n = 0;
    for (int b = 0; b < B; ++b) {
      const Band& band = size_.bands[at(b)];
      const int start = n;
      for (const int modes : band.narrow) {
        of.push_back(static_cast<std::uint8_t>(b));
        in_time.push_back(static_cast<std::uint8_t>(band.in_time));
        append(mix_in, with_zeros(W, band.in_time, Q, 0.5));
        append(mix_out, with_zeros(W, band.in_time, Q, 0.5));
        for (int i = 0; i < modes; ++i, ++n) {
          freq.push_back(80.0 + 0.4 * size_.rate_hz * n / N);
          turn.push_back(2.0 * kPi * freq.back());
          decay.push_back(20.0 + 0.01 * freq.back());
          append(step, turned(K * turn.back() / size_.rate_hz, 0.9));
          for (int state = 0; state < 2; ++state) {
            append(into, with_zeros(1, band.in_time, Q, 1.0 / (root(P) * root(band.patterns))));
            append(seen, with_zeros(1, band.in_time, Q, 1.0 / (root(N) * root(band.patterns))));
          }
        }
        narrow_first.push_back(n);
      }
      first.push_back(n);
      patterns.push_back(band.patterns);
      const std::string name = "band" + std::to_string(b);
      out.numbers(name + ".point_weight", at(P), at(band.patterns), many(P * band.patterns, 1.0));
      out.numbers(name + ".mode_weight", at(n - start), at(band.patterns),
                  many((n - start) * band.patterns, 1.0));
    }
    out.numbers("band.first_mode", first.size(), 1, first);
    out.numbers("band.patterns", at(B), 1, patterns);
    out.numbers("band.time_in", at(B * K), at(W), many(B * K * W, 0.3));
    out.numbers("band.time_out", at(B * (K + 2)), at(W), many(B * (K + 2) * W, 0.3));
    out.numbers("narrow.first_mode", narrow_first.size(), 1, narrow_first);
    out.bytes("narrow.band", of);
    out.bytes("narrow.patterns", in_time);
    out.numbers("narrow.mix_in", at(J * W), at(Q), mix_in);
    out.numbers("narrow.mix_out", at(J * W), at(Q), mix_out);
    out.numbers("mode.freq_hz", at(N), 1, freq);
    out.numbers("mode.turn_per_s", at(N), 1, turn);
    out.numbers("mode.decay_per_s", at(N), 1, decay);
    out.numbers("mode.block_step", at(N), 4, step);
    out.numbers("mode.into", at(N), at(2 * Q), into);
    out.numbers("mode.out", at(N), at(2 * Q), seen);
    out.numbers("mode.course", at(N), at(K + 1), many(N * (K + 1), 1e-5));
    out.numbers("mode.resistance", at(N), 1, Numbers(at(N), 1e-9));
    out.numbers("mode.hear_acceleration", at(N), 1, many(N, 1.0));
    out.numbers("mode.hear_velocity", at(N), 1, many(N, 1.0));
    return N;
  }

  /// The file.
  std::vector<std::byte> made() {
    MadeTable out;
    const int P = size_.points, M = size_.mics;
    const double T = 1.0 / size_.rate_hz;
    out.numbers("block.samples", 1, 1, {static_cast<double>(K)});
    out.numbers("block.rate_hz", 1, 1, {size_.rate_hz});
    strings_and_rows(out);
    const int N = bands_and_modes(out);
    // The spring: 20,000 per kg at every point, and less from one to another.
    const double turn = 2.0 * kPi * 0.45 * size_.rate_hz;
    out.numbers("spring.points", at(P), at(P), mirrored(P, 4000.0 / root(P), 20000.0));
    out.numbers("spring.time_in", at(K), 2, many(K * 2, 0.3));
    out.numbers("spring.time_out", at(K + 2), 2, many((K + 2) * 2, 0.3));
    out.numbers("spring.into", 2, 2, many(4, T));
    out.numbers("spring.out", 2, 2, many(4, 1.0));
    out.numbers("spring.block_step", 2, 2, turned(1.0, 0.5));
    out.numbers("spring.turn_per_s", 1, 1, {turn});
    const double resistance = 1e-9;
    out.numbers("spring.resistance", 1, 1, {resistance});
    // A mode that dies away, and what its resistance leaves behind (LoopSpring says why 2, -4, 4, -4 ..).
    Numbers spring_lags;
    for (int l = 0; l < K; ++l)
      spring_lags.push_back(T * (std::pow(0.8, l) * std::cos(1.3 * l) + resistance * (l == 0       ? 2.0
                                                                                      : l % 2 == 0 ? 4.0
                                                                                                   : -4.0)));
    out.numbers("spring.lags", at(K), 1, spring_lags);
    out.numbers("spring.rest", 1, 1, {1e-10});
    out.numbers("spring.swing", 1, 1, {2e-6});
    // The points: each gives way itself most of all.
    Numbers lags;
    for (int l = 0; l < K; ++l) {
      const double size = 0.4 * std::pow(0.8, l) * std::cos(1.1 * l);
      append(lags, mirrored(P, 0.2 * std::fabs(size) / root(P), size));
    }
    out.numbers("point.lags", at(K * P), at(P), lags);
    out.numbers("point.rest", at(P), at(P), mirrored(P, 1e-6 / root(P), 1e-6));
    out.numbers("point.swing", at(P), at(P), mirrored(P, 0.01 / root(P), 0.05));
    out.numbers("point.resistance", at(P), at(P), mirrored(P, 0.0, 1e-4));
    // The microphones.
    out.numbers("mic.place_m", at(M), 3, many(M * 3, 2.0));
    out.numbers("mic.distance_m", at(M), 1, Numbers(at(M), 1.0));
    out.numbers("mic.acceleration", at(M), at(N), many(M * N, 1e-3));
    out.numbers("mic.velocity", at(M), at(N), many(M * N, 1.0));
    const int rows = size_.directions * std::accumulate(size_.strings.begin(), size_.strings.end(), 0);
    out.numbers("mic.row_acceleration", at(M), at(rows), many(M * rows, 1e-3));
    out.numbers("mic.row_velocity", at(M), at(rows), many(M * rows, 1.0));
    return out.file();
  }

  std::mt19937_64 rng_;  ///< where the numbers come from
  Size size_;            ///< what to make
};

}  // namespace bdsmtest
