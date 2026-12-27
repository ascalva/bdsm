// -- Junctions / ClosedLoop, made: G = (1 + h * s)^-1 * h, lag by lag, and its spectra ----------------------
// OBJECT:    ClosedLoop::init and all of LoopCloser.
// INVARIANT: every unit of a step writes places of its own, and every sum has one order, so the bits of a
//            loop do not depend on who took which unit. G is symmetric: half of it is worked out, and the
//            other half is its mirror image.
// ENFORCED:  test: tests/cpp/test_block_board.cpp (against the loop solved sample by sample; units in another
//            order; numbers that are not finite).
// SEE:       closed_loop.hpp (the equations, and what each letter is); block_board_kernels.hpp (`multiply`,
//            `add_lags`, the tiles).
//
// The way through the file is the way of a loop: begin() puts the strings behind their own springs, group by
// group; couple() and mix() make s and u = h * s; invert() solves the first lag's matrix, and right_side()
// and solve() take the lags one after the other; transform() lays G down by frequency, and answer_locally()
// keeps what the rows of one key want to know of each other.

#include "bdsm/junctions/closed_loop.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace bdsm {
namespace {

using block_board_detail::add_lags;
using block_board_detail::kStrip;
using block_board_detail::multiply;
using block_board_detail::tile_at;
using block_board_detail::Vec;

/// Whether these n numbers are all finite.
bool finite(const double* x, std::size_t n) noexcept BDSM_NONBLOCKING {
  bool all = true;
  for (std::size_t i = 0; i < n; ++i) all = all && std::isfinite(x[i]);
  return all;
}

/// Turns the n x 2n numbers at m, a matrix with the unit matrix beside it, into the unit matrix and the
/// inverse: Gauss's elimination, taking the largest number of a column for its pivot. A matrix that has no
/// inverse leaves numbers that are not finite.
void eliminate(int n, double* m) noexcept BDSM_NONBLOCKING {
  const int row = 2 * n;
  for (int i = 0; i < n; ++i) {
    int p = i;
    for (int r = i + 1; r < n; ++r)
      if (std::fabs(m[r * row + i]) > std::fabs(m[p * row + i])) p = r;
    if (p != i) std::swap_ranges(m + i * row, m + (i + 1) * row, m + p * row);
    const double scale = 1.0 / m[i * row + i];
    for (int c = i; c < row; ++c) m[i * row + c] *= scale;
    for (int r = 0; r < n; ++r) {
      const double g = m[r * row + i];
      if (r == i || g == 0.0) continue;
      const double* BDSM_RESTRICT from = m + i * row;
      double* BDSM_RESTRICT to = m + r * row;
      for (int c = i; c < row; ++c) to[c] -= g * from[c];
    }
  }
}

/// u[q] += sum over |o| <= reach of h[q + o] s[o][q], for all points q, eight at a time: h may be read
/// `reach` numbers before and behind its row, s has one row of numbers for each o, from -reach on.
void add_band(int points, int reach, const double* h, const double* s, double* u) noexcept BDSM_NONBLOCKING {
  using V = Vec<double>;
  for (int q = 0; q < points; q += 8) {
    V sum[4];
    BDSM_SIMD_UNROLL
    for (int i = 0; i < 4; ++i) sum[i] = V::load(u + q + 2 * i);
    for (int o = 0; o <= 2 * reach; ++o) {
      BDSM_SIMD_UNROLL
      for (int i = 0; i < 4; ++i)
        sum[i] =
            simd::fmadd(V::load(h + q + (o - reach) + 2 * i), V::load(s + o * points + q + 2 * i), sum[i]);
    }
    BDSM_SIMD_UNROLL
    for (int i = 0; i < 4; ++i) simd::store(u + q + 2 * i, sum[i]);
  }
}

}  // namespace

/// Memory only; the numbers are a LoopCloser's affair.
Status ClosedLoop::init(Arena& arena, const BoardRows& rows) noexcept {
  *this = ClosedLoop{};
  if (!rows.ready()) return Status::invalid_argument;
  carve(arena, rows.counts());
  if (arena.failed()) {
    *this = ClosedLoop{};
    return Status::out_of_memory;
  }
  points_ = rows.counts().points;
  return Status::ok;
}

// ===========================================================================================================
// Before the first loop
// ===========================================================================================================

/// The board's lags, each row with zeros before and behind it, and the cosines and sines.
Status LoopCloser::init(Arena& arena, const LoopTable& t, const BoardRows& rows) noexcept {
  *this = LoopCloser{};
  const LoopCounts& n = t.counts();
  if (n.points == 0 || !rows.ready() || rows.counts().points != n.points || rows.counts().rows != n.rows())
    return Status::invalid_argument;
  carve(arena, rows.counts());
  if (arena.failed()) {
    *this = LoopCloser{};
    return Status::out_of_memory;
  }
  for (int l = 0; l < kBlock; ++l) {
    own_lags_[l] = t.arrays().spring_lags.number(at(l));
    for (int p = 0; p < points_; ++p)
      for (int q = 0; q < points_; ++q) h_at(l, p)[q] = t.arrays().lags.number(at(l * points_ + p), at(q));
  }
  for (int k = 0; k < ClosedLoop::kBins; ++k)
    for (int l = 0; l < kBlock; ++l) {
      // The angle within one turn, so that the cosines of all bins are as exact as each other.
      const double angle = std::numbers::pi * (k * l % (2 * kBlock)) / kBlock;
      cos_[at(k * kBlock + l)] = std::cos(angle);
      sin_[at(k * kBlock + l)] = -std::sin(angle);
    }
  rows_ = &rows;
  return Status::ok;
}

// ===========================================================================================================
// One loop
// ===========================================================================================================

/// All steps, one unit after the other.
Status LoopCloser::close(ClosedLoop& loop, const double* z) noexcept {
  const Status s = begin(loop, z);
  if (s != Status::ok) return s;
  for (int step = 0; step < steps(); ++step)
    for (int unit = 0; unit < units(step); ++unit) run(step, unit);
  return finish();
}

/// Refuses what cannot become a loop, and takes the strings behind their own springs.
Status LoopCloser::begin(ClosedLoop& loop, const double* z) noexcept BDSM_NONBLOCKING {
  loop.ready_ = false;
  out_ = nullptr;
  if (!ready() || loop.points() != points_ || z == nullptr) return Status::invalid_argument;
  const std::size_t numbers = at(rows_->counts().rows) * at(kBlock);
  if (loop.answer_.size() != numbers || !finite(z, numbers)) return Status::invalid_argument;
  out_ = &loop;
  std::copy_n(z, numbers, loop.answer_.data());
  for (const RowGroup& group : rows_->groups()) behind_own_springs(group);
  std::fill(wrong_.begin(), wrong_.end(), false);
  return Status::ok;
}

/// Eight points, or a strip of four, or a key; the steps in between are one unit.
int LoopCloser::units(int step) const noexcept BDSM_NONBLOCKING {
  if (step == 0 || step == 2) return 1;
  if (step == steps() - 1) return rows_->counts().keys;
  if (step == steps() - 2) return points_ / kStrip;
  return points_ / kPoints;
}

/// Step 0 to 2, then two steps for each lag, then the transform and the keys.
void LoopCloser::run(int step, int unit) noexcept BDSM_NONBLOCKING {
  if (step == 0) return couple();
  if (step == 1) return mix(unit * kPoints);
  if (step == 2) return invert();
  if (step == steps() - 1) return answer_locally(rows_->keys()[at(unit)]);
  if (step == steps() - 2) return transform(unit);
  const int lag = (step - kFirstLag) / 2;
  if ((step - kFirstLag) % 2 == 0) return right_side(lag, unit * kPoints);
  return solve(lag, unit * kPoints);
}

/// Asks every strip, and the answers of the keys' own rows, whether a number went astray.
Status LoopCloser::finish() noexcept BDSM_NONBLOCKING {
  if (out_ == nullptr) return Status::invalid_argument;
  // Whatever goes wrong before arrives in G; the answers of the rows are made of G and of q and z'.
  bool good = finite(out_->local_.data(), out_->local_.size());
  for (const bool wrong : wrong_) good = good && !wrong;
  out_->ready_ = good;
  out_ = nullptr;
  return good ? Status::ok : Status::unstable;
}

// -----------------------------------------------------------------------------------------------------------
// The strings behind their own springs
// -----------------------------------------------------------------------------------------------------------

/// With M = z * y, y being give times the lags of a spring, q comes lag by lag from (1 + M) * q = 1:
///
///     (1 + M(0)) q(0) = 1,      (1 + M(0)) q(m) = -sum over i < m of M(m - i) q(i)
///
/// and z' = q * z. By the equation z' is the same both ways, for it is (1/z + y)^-1; rounded it is not quite,
/// so both ways get their mean.
///
/// `settle` is q(0) again, seen from the springs: give (1 + M(0))^-1, how far the rows go if the strings pull
/// by 1 N each as long as nothing gives way.
void LoopCloser::behind_own_springs(const RowGroup& group) noexcept BDSM_NONBLOCKING {
  constexpr int kMost = LoopTable::kUnison;
  const int n = group.rows;
  double m_of[kMost][kMost][kBlock] = {};  // M
  for (int i = 0; i < n; ++i) {
    alignas(kCacheLine) double once[kBlock] = {};  // of a give of 1
    add_lags(out_->answer(group.row[i]), own_lags_, once);
    for (int j = 0; j < n; ++j)
      for (int l = 0; l < kBlock; ++l) m_of[i][j][l] = group.give[i][j] * once[l];
  }
  double both[2 * kMost * kMost] = {};  // 1 + M(0), and the unit matrix beside it
  for (int i = 0; i < n; ++i) {
    for (int j = 0; j < n; ++j) both[i * 2 * n + j] = m_of[i][j][0] + (i == j ? 1.0 : 0.0);
    both[i * 2 * n + n + i] = 1.0;
  }
  eliminate(n, both);

  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      double x = 0.0;
      for (int k = 0; k < n; ++k) x += group.give[i][k] * both[k * 2 * n + n + j];
      out_->settle_[at(group.first_pair + i * n + j)] = x;
    }

  double* const share = this->share(group, 0, 0);
  double* const seen = this->seen(group, 0, 0);
  for (int l = 0; l < kBlock; ++l)
    for (int c = 0; c < n; ++c) {
      double right[kMost] = {};
      for (int i = 0; i < n; ++i) {
        right[i] = l == 0 && i == c ? 1.0 : 0.0;
        for (int e = 0; e < l; ++e)
          for (int j = 0; j < n; ++j) right[i] -= m_of[i][j][l - e] * share[(j * n + c) * kBlock + e];
      }
      for (int i = 0; i < n; ++i) {
        double x = 0.0;
        for (int j = 0; j < n; ++j) x += both[i * 2 * n + n + j] * right[j];
        share[(i * n + c) * kBlock + l] = x;
      }
    }
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      double* const x = seen + (i * n + j) * kBlock;
      std::fill_n(x, kBlock, 0.0);
      add_lags(share + (i * n + j) * kBlock, out_->answer(group.row[j]), x);
    }
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < i; ++j)
      for (int l = 0; l < kBlock; ++l) {
        double& one = seen[(i * n + j) * kBlock + l];
        double& other = seen[(j * n + i) * kBlock + l];
        one = other = 0.5 * (one + other);
      }
}

// -----------------------------------------------------------------------------------------------------------
// G, lag by lag
// -----------------------------------------------------------------------------------------------------------

/// s(l) from point q to point q + o is the sum, over all pairs of rows (a, b) of a group, of a's weight at
/// q + o, z'(a, b) and b's weight at q. Only points that rows of one group read meet here, and these stand
/// side by side; so s has a band of numbers along its diagonal, and it is stored by the distance o.
void LoopCloser::couple() noexcept BDSM_NONBLOCKING {
  std::fill(s_.begin(), s_.end(), 0.0);
  for (const RowGroup& group : rows_->groups())
    for (int a = 0; a < group.rows; ++a)
      for (int b = 0; b < group.rows; ++b) {
        const RowReads& to = rows_->reads(group.row[a]);
        const RowReads& from = rows_->reads(group.row[b]);
        const double* const z = seen(group, a, b);
        for (int i = 0; i < LoopTable::kReads; ++i)
          for (int j = 0; j < LoopTable::kReads; ++j)
            for (int l = 0; l < kBlock; ++l)
              s_at(l, to.point[i] - from.point[j])[from.point[j]] += to.weight[i] * from.weight[j] * z[l];
      }
}

/// u(m) = sum over i <= m of h(i) s(m - i).
void LoopCloser::mix(int first) noexcept BDSM_NONBLOCKING {
  for (int m = 0; m < kBlock; ++m)
    for (int p = first; p < first + kPoints; ++p) {
      double* const u = u_at(m, p);
      std::fill_n(u, points_, 0.0);
      for (int i = 0; i <= m; ++i) add_band(points_, reach_, h_at(i, p), s_at(m - i, -reach_), u);
    }
}

/// One matrix of all points, by elimination: the only step that cannot be shared.
void LoopCloser::invert() noexcept BDSM_NONBLOCKING {
  const int n = points_;
  for (int i = 0; i < n; ++i) {
    double* const row = work_.data() + at(i) * at(2 * n);
    std::copy_n(u_at(0, i), n, row);
    row[i] += 1.0;
    std::fill_n(row + n, n, 0.0);
    row[n + i] = 1.0;
  }
  eliminate(n, work_.data());
  for (int i = 0; i < n; ++i)
    std::copy_n(work_.data() + at(i) * at(2 * n) + n, n, first_.data() + at(i) * at(n));
}

/// One long product for each lag before this one: nearly all of the work is here.
void LoopCloser::right_side(int m, int first) noexcept BDSM_NONBLOCKING {
  const int n = points_;
  double* const right = right_.data() + at(first) * at(n);
  std::fill_n(right, kPoints * n, 0.0);
  for (int i = 0; i < m; ++i) multiply(kPoints, n, n, u_at(m - i, first), n, g_at(i, 0), n, right, n, true);
  for (int p = 0; p < kPoints; ++p)
    for (int q = 0; q < n; ++q) right[p * n + q] = h_at(m, first + p)[q] - right[p * n + q];
}

/// By the equation G is symmetric; rounded it is not quite. So one half is worked out, and the other is its
/// mirror image.
void LoopCloser::solve(int m, int first) noexcept BDSM_NONBLOCKING {
  const int n = points_;
  multiply(kPoints, first + kPoints, n, first_.data() + at(first) * at(n), n, right_.data(), n,
           g_at(m, first), n);
  // What stands above the diagonal is written by the unit of its mirror image, and by no other.
  for (int p = first; p < first + kPoints; ++p)
    for (int q = 0; q < p; ++q) g_at(m, q)[p] = g_at(m, p)[q];
}

// -----------------------------------------------------------------------------------------------------------
// What is kept of it
// -----------------------------------------------------------------------------------------------------------

/// The 16 pairs of points of a tile are transformed together, [bin][pair] = sum over the lags of [bin][lag]
/// [lag][pair], and then laid down column by column, real parts and imaginary parts apart.
void LoopCloser::transform(int strip) noexcept BDSM_NONBLOCKING {
  constexpr int kPairs = kStrip * kStrip;
  constexpr int kBins = ClosedLoop::kBins;
  alignas(kCacheLine) double lags[kBlock * kPairs];
  alignas(kCacheLine) double re[kBins * kPairs], im[kBins * kPairs];
  bool good = true;
  for (int j = 0; j <= strip; ++j) {
    for (int l = 0; l < kBlock; ++l)
      for (int r = 0; r < kStrip; ++r)
        for (int c = 0; c < kStrip; ++c)
          lags[l * kPairs + c * kStrip + r] = g_at(l, kStrip * strip + r)[kStrip * j + c];
    good = good && finite(lags, at(kBlock * kPairs));
    multiply(kBins, kPairs, kBlock, cos_.data(), kBlock, lags, kPairs, re, kPairs);
    multiply(kBins, kPairs, kBlock, sin_.data(), kBlock, lags, kPairs, im, kPairs);
    for (int k = 0; k < kBins; ++k)
      for (int c = 0; c < kStrip; ++c)
        for (int r = 0; r < kStrip; ++r) {
          const double x = re[k * kPairs + c * kStrip + r], y = im[k * kPairs + c * kStrip + r];
          const std::size_t place = tile_at(strip, j) + at(2 * kStrip * c + r);
          if (k < ClosedLoop::kFloatBins) {
            float* const matrix = out_->low_.data() + at(k) * out_->matrix_;
            matrix[place] = static_cast<float>(x);
            matrix[place + kStrip] = static_cast<float>(y);
          } else {
            double* const matrix = out_->high_.data() + at(k - ClosedLoop::kFloatBins) * out_->matrix_;
            matrix[place] = x;
            matrix[place + kStrip] = y;
          }
        }
  }
  wrong_[at(strip)] = !good;
}

/// One newton more at row j, in sample 0. Its group's strings and springs share it out (q), the points under
/// them answer (-G), and each group of the key hears that as b; its strings then pull by -(z' * b), and by -q
/// in the group of row j itself, and what they pull goes into their own springs:
///
///     d = b - y * (z' * b + q),      q only in the group of j
void LoopCloser::answer_locally(const KeyRows& key) noexcept BDSM_NONBLOCKING {
  constexpr int kMost = LoopTable::kUnison;
  for (int j = 0; j < key.rows; ++j) {
    const RowGroup& from = rows_->groups()[at(rows_->group_of(key.row[j]))];
    int own = 0;
    while (from.row[own] != key.row[j]) ++own;
    for (int i = 0; i < key.rows; ++i) {
      const RowGroup& to = rows_->groups()[at(rows_->group_of(key.row[i]))];
      // 1. b, at every row of the group that row i is in.
      alignas(kCacheLine) double back[kMost][kBlock] = {};
      for (int a = 0; a < to.rows; ++a)
        for (int b = 0; b < from.rows; ++b) {
          const RowReads& hears = rows_->reads(to.row[a]);
          const RowReads& pushes = rows_->reads(from.row[b]);
          alignas(kCacheLine) double lag[kBlock] = {};
          for (int l = 0; l < kBlock; ++l)
            for (int p = 0; p < LoopTable::kReads; ++p)
              for (int q = 0; q < LoopTable::kReads; ++q)
                lag[l] -= hears.weight[p] * pushes.weight[q] * g_at(l, hears.point[p])[pushes.point[q]];
          add_lags(share(from, b, own), lag, back[a]);
        }
      // 2. What the group's strings pull then, as row i's own spring feels it.
      int self = 0;
      while (to.row[self] != key.row[i]) ++self;
      alignas(kCacheLine) double force[kBlock] = {};
      for (int a = 0; a < to.rows; ++a) {
        alignas(kCacheLine) double pull[kBlock] = {};
        for (int b = 0; b < to.rows; ++b) add_lags(seen(to, a, b), back[b], pull);
        for (int l = 0; l < kBlock; ++l) {
          if (&to == &from) pull[l] += share(to, a, own)[l];
          force[l] -= to.give[self][a] * pull[l];
        }
      }
      double* const d = out_->local_.data() + at(key.first_pair + i * key.rows + j) * at(kBlock);
      std::copy_n(back[self], kBlock, d);
      add_lags(own_lags_, force, d);
    }
  }
}

}  // namespace bdsm
