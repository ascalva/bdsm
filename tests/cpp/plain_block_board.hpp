#pragma once
// -- Tests / the plain board: a block table's soundboard played without any shortcut, and strings for it ----
// OBJECT:    the soundboard of a block table with every mode written out and the loop with the strings solved
//            sample by sample (PlainBoard); the simplest strings that such a loop can have (Hangers).
// INVARIANT: no code of the core works here but the reader of the table: the board keeps no patterns, knows
//            no transform, and solves one sample after the other. So what it plays is what the table says.
// ENFORCED:  test: test_block_board.cpp and test_loop_board.cpp hold the core's board against it; that it
//            agrees with the engine's own steps is shown for the same way of playing in Python
//            (tests/python/test_blocks.py, tools/bdsmtools/blocks/play.py).
// SEE:       bdsm/tables/loop_table.hpp (the numbers); bdsm/junctions/block_board.hpp (the same board, fast);
//            small_block_board.hpp, made_loop_table.hpp (tables to play).
//
// Speed is no concern here, and a small board of 24 points and 54 modes takes some milliseconds a block. All
// forces and motions are kept row by row, [row][sample], as the core keeps them.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/tables/loop_table.hpp"

#include "test_util.hpp"

/// What the tests of boards in blocks share: these two, a short name for the samples of a block, and lists
/// of numbers.
namespace bdsmtest::blocks {

inline constexpr int K = bdsm::LoopTable::kBlock;  ///< samples in a block
using Numbers = std::vector<double>;               ///< mostly [row][sample]

/// i as an index.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// n numbers between -1 and 1.
template <class T = double>
std::vector<T> random_numbers(std::mt19937_64& rng, int n) {
  std::uniform_real_distribution<double> spread(-1.0, 1.0);
  std::vector<T> x(at(n));
  for (T& y : x) y = static_cast<T>(spread(rng));
  return x;
}

/// The largest |x|.
inline double largest(std::span<const double> x) {
  double all = 0.0;
  for (const double y : x) all = std::max(all, std::fabs(y));
  return all;
}
/// The largest difference of two lists of the same length.
inline double apart(std::span<const double> x, std::span<const double> y) {
  REQUIRE(x.size() == y.size());
  double all = 0.0;
  for (std::size_t i = 0; i < x.size(); ++i) all = std::max(all, std::fabs(x[i] - y[i]));
  return all;
}

/// The strings of a test: every row's end hangs on a spring, moves through a resistance, and is pulled by a
/// force that may change from block to block. With v the row's mean speed in a sample and x the mean of its
/// places at the sample's two ends, it is pulled by e = -(resistance v + stiffness x + pull).
struct Hangers {
  double sample_s;     ///< T [s]
  Numbers resistance;  ///< [row] [N s/m]
  Numbers stiffness;   ///< [row] [N/m]
  Numbers pull;        ///< [row][sample] [N]

  /// The same strings on every row, not pulled.
  Hangers(const bdsm::LoopTable& t, double resistance_, double stiffness_)
      : sample_s(1.0 / t.rate_hz()),
        resistance(at(t.counts().rows()), resistance_),
        stiffness(at(t.counts().rows()), stiffness_),
        pull(at(t.counts().rows() * K), 0.0) {}

  /// How the pull of row r answers its moves: z [lag]. A speed that changes by 1 in sample 0 is there by half
  /// in that sample's mean, and in full in the next ones; the place follows as its sum.
  [[nodiscard]] double answer(int r, int lag) const {
    const double speed = lag == 0 ? 0.5 : 1.0, place = sample_s * (lag == 0 ? 0.25 : lag);
    return resistance[at(r)] * speed + stiffness[at(r)] * place;
  }
  /// z [row][lag].
  [[nodiscard]] Numbers answers() const {
    Numbers z(pull.size());
    for (int r = 0; r < rows(); ++r)
      for (int l = 0; l < K; ++l) z[at(r * K + l)] = answer(r, l);
    return z;
  }
  /// What row r pulls in sample m of a block if its speed stays what it is at the start.
  [[nodiscard]] double kept(int r, int m, const double* speeds, const double* places) const {
    const double v = speeds[r];
    return resistance[at(r)] * v + stiffness[at(r)] * (places[r] + sample_s * v * (m + 0.5)) +
           pull[at(r * K + m)];
  }
  /// r [row][sample].
  [[nodiscard]] Numbers pulls(const double* speeds, const double* places) const {
    Numbers x(pull.size());
    for (int r = 0; r < rows(); ++r)
      for (int m = 0; m < K; ++m) x[at(r * K + m)] = kept(r, m, speeds, places);
    return x;
  }
  /// What the springs hold [J].
  [[nodiscard]] double energy(const double* places) const {
    double all = 0.0;
    for (int r = 0; r < rows(); ++r) all += 0.5 * stiffness[at(r)] * places[r] * places[r];
    return all;
  }
  /// What the resistances take in a block [J].
  [[nodiscard]] double lost(const double* speeds, const double* moves) const {
    double all = 0.0;
    for (int r = 0; r < rows(); ++r) {
      double v = speeds[r];
      for (int m = 0; m < K; ++m) {
        const double mean = v + 0.5 * moves[r * K + m];
        all += sample_s * resistance[at(r)] * mean * mean;
        v += moves[r * K + m];
      }
    }
    return all;
  }
  /// How many.
  [[nodiscard]] int rows() const { return static_cast<int>(resistance.size()); }
};

/// The inverse of an n x n matrix, by elimination.
inline Numbers inverse(int n, Numbers m) {
  Numbers x(m.size(), 0.0);
  for (int i = 0; i < n; ++i) x[at(i * n + i)] = 1.0;
  for (int i = 0; i < n; ++i) {
    int p = i;
    for (int r = i; r < n; ++r)
      if (std::fabs(m[at(r * n + i)]) > std::fabs(m[at(p * n + i)])) p = r;
    REQUIRE(m[at(p * n + i)] != 0.0);
    for (int c = 0; c < n; ++c) {
      std::swap(m[at(i * n + c)], m[at(p * n + c)]);
      std::swap(x[at(i * n + c)], x[at(p * n + c)]);
    }
    for (int r = 0; r < n; ++r) {
      if (r == i) continue;
      const double g = m[at(r * n + i)] / m[at(i * n + i)];
      for (int c = 0; c < n; ++c) {
        m[at(r * n + c)] -= g * m[at(i * n + c)];
        x[at(r * n + c)] -= g * x[at(i * n + c)];
      }
    }
  }
  for (int r = 0; r < n; ++r)
    for (int c = 0; c < n; ++c) x[at(r * n + c)] /= m[at(r * n + r)];
  return x;
}

/// A block table's board as tools/bdsmtools/blocks/play.py plays it, all in rows: every mode has its own
/// numbers for each of the 32 forces and the 34 numbers that it says, and what the points do between is
/// multiplied out.
class PlainBoard {
 public:
  Numbers a, d, e;       ///< [row][sample]: free moves, moves, forces
  Numbers speed, place;  ///< [row], at the start of the block for which `a` holds

  /// The board of this table, at rest.
  explicit PlainBoard(const bdsm::LoopTable& t)
      : t_(t), R_(t.counts().rows()), P_(t.counts().points), N_(t.counts().modes), T_(1.0 / t.rate_hz()) {
    const bdsm::LoopArrays& x = t.arrays();
    const bdsm::LoopCounts& n = t.counts();
    // 1. The rows: what they read of the points, and their own springs.
    reads_.assign(at(R_ * P_), 0.0), give_.assign(at(R_ * R_), 0.0);
    for (int r = 0; r < R_; ++r) {
      for (int i = 0; i < 4; ++i)
        reads_[at(r * P_ + x.point.byte(at(4 * r + i)))] = x.point_weight.number(at(r), at(i));
      const int first = r - t.unison(r % n.strings);
      for (int w = 0; w < t.strings_of(t.note(r % n.strings)); ++w)
        give_[at(r * R_ + first + w)] = x.own_spring.number(at(r), at(w));
    }
    // 2. The modes at the rows, and their patterns in time multiplied out.
    felt_.assign(at(R_ * N_), 0.0), into_.assign(at(N_ * 2 * K), 0.0),
        says_.assign(at(N_ * 2 * (K + 2)), 0.0);
    for (int j = 0; j < n.narrow; ++j) {
      const bdsm::LoopNarrow of = t.narrow(j);
      const bdsm::LoopBand& band = t.band(of.band);
      for (int m = of.first; m < of.first + of.modes; ++m) {
        for (int r = 0; r < R_; ++r)
          for (int p = 0; p < P_; ++p)
            for (int q = 0; q < band.patterns; ++q)
              felt_[at(r * N_ + m)] += reads_[at(r * P_ + p)] * band.point_weight.number(at(p), at(q)) *
                                       band.mode_weight.number(at(m - band.first), at(q));
        for (int s = 0; s < 2; ++s)
          for (int k = 0; k < of.patterns; ++k)
            for (int i = 0; i < 12; ++i) {
              const double in = x.into.number(at(m), at(8 * s + k)) * x.mix_in.number(at(12 * j + i), at(k));
              const double out = x.out.number(at(m), at(8 * s + k)) * x.mix_out.number(at(12 * j + i), at(k));
              for (int l = 0; l < K; ++l)
                into_[at((m * 2 + s) * K + l)] += in * x.time_in.number(at(of.band * K + l), at(i));
              for (int l = 0; l < K + 2; ++l)
                says_[at((m * 2 + s) * (K + 2) + l)] +=
                    out * x.time_out.number(at(of.band * (K + 2) + l), at(i));
            }
      }
    }
    // 3. Matrices over the points, as the rows feel them: the spring's, the references', the lags'.
    spring_ = at_rows([&](int p, int q) { return x.spring_points.number(at(p), at(q)); });
    rest_ = at_rows([&](int p, int q) { return x.rest.number(at(p), at(q)); });
    swing_ = at_rows([&](int p, int q) { return x.swing.number(at(p), at(q)); });
    for (int l = 0; l < K; ++l) {
      lags_.push_back(at_rows([&](int p, int q) { return x.lags.number(at(l * P_ + p), at(q)); }));
      for (int i = 0; i < R_ * R_; ++i) lags_.back()[at(i)] += give_[at(i)] * x.spring_lags.number(at(l));
    }
    for (int i = 0; i < R_ * R_; ++i) {
      spring_[at(i)] += give_[at(i)];
      rest_[at(i)] += give_[at(i)] * x.spring_rest_m;
      swing_[at(i)] += give_[at(i)] * x.spring_swing_m_per_s;
    }
    for (Numbers* y : {&a, &d, &e}) y->assign(at(R_ * K), 0.0);
    for (Numbers* y : {&speed, &place, &steady_, &swinging_}) y->assign(at(R_), 0.0);
    modes_.assign(at(2 * N_), 0.0), springs_.assign(at(2 * R_), 0.0);
    free();
  }

  /// A block with strings that pull by r [row][sample] if their ends keep their speed, and answer by z
  /// [row][lag]: solved sample by sample. After it, d and e are this block's, and a, speed, place the next
  /// one's.
  void block(const Numbers& r, const Numbers& z) {
    // 1. The equation of one sample: (1 + Y(0) z(0)) d(m) = what is known - Y(0) (what is pulled).
    Numbers first(at(R_ * R_));
    for (int i = 0; i < R_; ++i)
      for (int j = 0; j < R_; ++j)
        first[at(i * R_ + j)] = (i == j ? 1.0 : 0.0) + lags_[0][at(i * R_ + j)] * z[at(j * K)];
    first = inverse(R_, first);
    Numbers g(at(R_ * K));
    for (int m = 0; m < K; ++m) {
      Numbers known(at(R_)), pulled(at(R_));
      for (int i = 0; i < R_; ++i) {
        const double sign = m % 2 == 0 ? 1.0 : -1.0;
        known[at(i)] = a[at(i * K + m)];
        for (int l = 1; l <= m; ++l)
          for (int j = 0; j < R_; ++j) known[at(i)] += lags_[at(l)][at(i * R_ + j)] * g[at(j * K + m - l)];
        pulled[at(i)] = r[at(i * K + m)] + steady_[at(i)] + sign * swinging_[at(i)];
        for (int l = 1; l <= m; ++l) pulled[at(i)] += z[at(i * K + l)] * d[at(i * K + m - l)];
      }
      Numbers right = known;
      for (int i = 0; i < R_; ++i)
        for (int j = 0; j < R_; ++j) right[at(i)] -= lags_[0][at(i * R_ + j)] * pulled[at(j)];
      for (int i = 0; i < R_; ++i) {
        double sum = 0.0;
        for (int j = 0; j < R_; ++j) sum += first[at(i * R_ + j)] * right[at(j)];
        d[at(i * K + m)] = sum;
      }
      for (int i = 0; i < R_; ++i) g[at(i * K + m)] = -(pulled[at(i)] + z[at(i * K)] * d[at(i * K + m)]);
    }
    for (int i = 0; i < R_; ++i)
      for (int m = 0; m < K; ++m)
        e[at(i * K + m)] = g[at(i * K + m)] + steady_[at(i)] + (m % 2 == 0 ? 1.0 : -1.0) * swinging_[at(i)];
    end(g);
    free();
  }

 private:
  /// A matrix over the points as the rows feel it, W x W'.
  template <class Matrix>
  [[nodiscard]] Numbers at_rows(Matrix x) const {
    Numbers half(at(R_ * P_)), all(at(R_ * R_));
    for (int r = 0; r < R_; ++r)
      for (int q = 0; q < P_; ++q)
        for (int p = 0; p < P_; ++p) half[at(r * P_ + q)] += reads_[at(r * P_ + p)] * x(p, q);
    for (int r = 0; r < R_; ++r)
      for (int s = 0; s < R_; ++s)
        for (int q = 0; q < P_; ++q) all[at(r * R_ + s)] += half[at(r * P_ + q)] * reads_[at(s * P_ + q)];
    return all;
  }

  /// play.py's steps 2 to 5 without the forces of the block: a, from the states and the references.
  void free() {
    const bdsm::LoopArrays& x = t_.arrays();
    for (int r = 0; r < R_; ++r) {
      Numbers edges(at(K + 2), 0.0);  // the speeds at the 33 edges, and the place at the start over K T
      for (int l = 0; l < K + 2; ++l) {
        for (int m = 0; m < 2 * N_; ++m)
          edges[at(l)] += felt_[at(r * N_ + m / 2)] * modes_[at(m)] * says_[at(m * (K + 2) + l)];
        for (int s = 0; s < R_; ++s)
          for (int i = 0; i < 2; ++i)
            for (int k = 0; k < 2; ++k)
              edges[at(l)] += spring_[at(r * R_ + s)] * springs_[at(2 * s + i)] *
                              x.spring_out.number(at(i), at(k)) * x.spring_time_out.number(at(l), at(k));
      }
      for (int s = 0; s < R_; ++s) {
        for (int l = 0; l <= K; ++l)
          edges[at(l)] += (l % 2 == 0 ? 1.0 : -1.0) * swing_[at(r * R_ + s)] * swinging_[at(s)];
        edges[at(K + 1)] += rest_[at(r * R_ + s)] * steady_[at(s)] / (K * T_);
      }
      const double jump = edges[0] - speed[at(r)];
      const double gap = K * T_ * edges[at(K + 1)] - place[at(r)] + 0.5 * T_ * jump;
      for (int m = 0; m < K; ++m) {
        const auto bump = [&](int j) { return (1.0 - std::cos(2.0 * kPi * j / K)) / (K * T_); };
        a[at(r * K + m)] = edges[at(m + 1)] - edges[at(m)] + gap * (bump(m + 1) - bump(m));
      }
      a[at(r * K)] += jump;
    }
  }

  /// The states, the references, and the rows' places and speeds at the block's end.
  void end(const Numbers& g) {
    const bdsm::LoopArrays& x = t_.arrays();
    for (int m = 0; m < N_; ++m) {
      Numbers force(at(K), 0.0);
      for (int r = 0; r < R_; ++r)
        for (int l = 0; l < K; ++l) force[at(l)] += felt_[at(r * N_ + m)] * g[at(r * K + l)];
      double next[2] = {};
      for (int s = 0; s < 2; ++s) {
        next[s] = x.block_step.number(at(m), at(2 * s)) * modes_[at(2 * m)] +
                  x.block_step.number(at(m), at(2 * s + 1)) * modes_[at(2 * m + 1)];
        for (int l = 0; l < K; ++l) next[s] += into_[at((2 * m + s) * K + l)] * force[at(l)];
      }
      modes_[at(2 * m)] = next[0], modes_[at(2 * m + 1)] = next[1];
    }
    for (int r = 0; r < R_; ++r) {
      double f[2] = {}, next[2] = {};
      for (int l = 0; l < K; ++l)
        for (int k = 0; k < 2; ++k) f[k] += x.spring_time_in.number(at(l), at(k)) * g[at(r * K + l)];
      for (int s = 0; s < 2; ++s)
        for (int k = 0; k < 2; ++k)
          next[s] += x.spring_step.number(at(s), at(k)) * springs_[at(2 * r + k)] +
                     x.spring_into.number(at(s), at(k)) * f[k];
      springs_[at(2 * r)] = next[0], springs_[at(2 * r + 1)] = next[1];
      for (int m = 0; m < K; ++m) {
        steady_[at(r)] += g[at(r * K + m)] / K;
        swinging_[at(r)] += (m % 2 == 0 ? 1.0 : -1.0) * g[at(r * K + m)] / K;
        place[at(r)] += T_ * (speed[at(r)] + 0.5 * d[at(r * K + m)]);
        speed[at(r)] += d[at(r * K + m)];
      }
    }
  }

  const bdsm::LoopTable& t_;       ///< the table
  int R_, P_, N_;                  ///< rows, points, modes
  double T_;                       ///< the time of a sample [s]
  Numbers reads_;                  ///< [row][point]
  Numbers give_;                   ///< [row][row]: the own springs
  Numbers felt_;                   ///< [row][mode]
  Numbers into_;                   ///< [mode][2][sample]
  Numbers says_;                   ///< [mode][2][edge]
  Numbers spring_, rest_, swing_;  ///< [row][row], own springs and all
  std::vector<Numbers> lags_;      ///< [lag] of the same
  Numbers steady_, swinging_;      ///< [row]
  Numbers modes_;                  ///< [mode][2]
  Numbers springs_;                ///< [row][2]: the spring's states under each row's forces
};

}  // namespace bdsmtest::blocks
