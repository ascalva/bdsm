// -- Assemblies / LiveBody: the plan's matrices, and one sample ---------------------------------------------
// OBJECT:    how LiveBody finds its ways from the strings' ends to the rows and back, the matrices with which
//            a sample is solved in the rows, and the sample.
// INVARIANT: S is built from the very ways that a sample goes, so what is solved is what is done; Q, S and H
//            are symmetric to the last bit, the mean of what was found for both halves (of H only one half is
//            stored); every sum has one fixed order.
// ENFORCED:  test: test_live_body.cpp (against a full matrix between all ends, which knows no rows).
// SEE:       live_body.hpp (the overview: the letters used here); la/dense.hpp (the equations' solution);
//            la/dense_strips.hpp, la/symmetric_strips.hpp (the products).

#include "bdsm/assemblies/live_body.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

#include "bdsm/fp.hpp"
#include "bdsm/la/dense.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

namespace {

constexpr int kStrings = OwnBlocks::kStrings;
constexpr int kSeats = OwnBlocks::kSeats;
/// The most seats that a board can have: every key's in both directions.
constexpr int kMostSeats = LiveBoard::kKeys / OwnBlocks::kChunkKeys * OwnBlocks::kChunkSeats;
static_assert(LiveBoard::kKeys % OwnBlocks::kChunkKeys == 0);

/// Where the ends of a board's strings have their seats, as OwnBlocks gives them.
struct Seats {
  int end[kMostSeats];  ///< per seat its end, -1 for none
  int count = 0;        ///< how many seats, in whole chunks

  /// For board b, key after key of those that have strings.
  explicit Seats(const LiveBoard& b) noexcept {
    for (int& e : end) e = -1;
    int keys = 0;
    for (int k = 0; k < LiveBoard::kKeys; ++k) {
      if (b.strings_of_key(k) == 0) continue;
      for (int direction = 0; direction < LiveBoard::kDirections; ++direction)
        for (int i = 0; i < b.strings_of_key(k); ++i)
          end[OwnBlocks::seat_of(OwnBlocks::set_of(keys, direction), i)] =
              direction * b.strings() + b.string_of(kBoardDescriptionLowNote + k, i);
      ++keys;
    }
    count = (keys + OwnBlocks::kChunkKeys - 1) / OwnBlocks::kChunkKeys * OwnBlocks::kChunkSeats;
  }
};

/// The run that point j of board b belongs to.
int run_of(const LiveBoard& b, int j) noexcept {
  int k = 0;
  while (k + 1 < LiveBoard::kRuns && j >= b.run(k).point + b.run(k).points) ++k;
  return k;
}
/// Whether every set's strings stand on one run: S has no numbers between two of them.
bool on_one_run(const LiveBoard& b, const Seats& seats) noexcept {
  for (int s = 0; s < seats.count / kStrings; ++s) {
    int run = -1;
    for (int i = 0; i < kStrings; ++i) {
      const int end = seats.end[OwnBlocks::seat_of(s, i)];
      for (int k = 0; end >= 0 && k < 4; ++k) {
        if (b.reads(end).weight[k] == 0.0) continue;
        const int in = run_of(b, b.reads(end).at[k]);
        if (run >= 0 && in != run) return false;
        run = in;
      }
    }
  }
  return true;
}

}  // namespace

// ===========================================================================================================
// Building
// ===========================================================================================================

namespace {

/// The row of run x that its point i is itself: the one with the weight 1, if all others have none. -1 for a
/// point that is a mixture.
int row_itself(const LiveRun& x, int i) noexcept {
  int row = -1;
  for (int j = 0; j < x.rows; ++j) {
    const double w = x.weight[static_cast<std::size_t>(i * x.rows + j)];
    if (w == 0.0) continue;
    if (w != 1.0 || row >= 0) return -1;
    row = j;
  }
  return row;
}

}  // namespace

/// Run after run: how many of its points are rows, and what the others take.
LiveBody::Sizes LiveBody::lay_out(const LiveBoard& b, Run (&run)[kRuns]) noexcept {
  Sizes z;
  const la::SymmetricStrips half(b.rows());
  z.rows = at(half.rows()), z.solution = half.numbers(), z.answers = half.answers();
  z.points = at((b.points() + 3) / 4 * 4);
  for (int k = 0; k < kRuns; ++k) {
    const LiveRun x = b.run(k);
    Run& y = run[k];
    y = {};
    if (x.rows == 0 || x.points == 0) continue;
    y.row = x.row, y.rows = x.rows, y.first = static_cast<int>(z.mixed);
    y.c = z.c, y.s = z.s;
    int others = 0;
    for (int i = 0; i < x.points; ++i) others += row_itself(x, i) < 0 ? 1 : 0;
    z.same += at(x.points - others), z.others += at(others);
    y.reads = la::DenseStrips(others, x.rows);
    y.strings = la::DenseStrips(x.rows, x.rows);
    z.mixed += at(y.reads.rows()), z.c += y.reads.numbers(), z.s += y.strings.numbers();
  }
  return z;
}

namespace {

/// How much of point `point` of board b the end `end` reads: the sum over those of its four that are this
/// one. 0 for no end.
double read_of(const LiveBoard& b, int end, int point) noexcept {
  double w = 0.0;
  for (int k = 0; end >= 0 && k < 4; ++k)
    if (b.reads(end).at[k] == point) w += b.reads(end).weight[k];
  return w;
}
/// The points from the first to the last one that the strings on pack p's seats read, first and count.
std::pair<int, int> points_of(const LiveBoard& b, const Seats& seats, int p) noexcept {
  int first = b.points(), last = -1;
  for (int i = p * kSeats; i < (p + 1) * kSeats; ++i)
    for (int k = 0; seats.end[i] >= 0 && k < 4; ++k)
      if (b.reads(seats.end[i]).weight[k] != 0.0) {
        first = std::min<int>(first, b.reads(seats.end[i]).at[k]);
        last = std::max<int>(last, b.reads(seats.end[i]).at[k]);
      }
  return last < 0 ? std::pair{0, 0} : std::pair{first, last - first + 1};
}

/// A chunk's forces on points begin on a line of its own: numbers on such a line.
constexpr std::size_t kLine = rt::kSharingGranule / sizeof(double);

/// The numbers of W and of the packs' forces on points, for the ways of all packs, which put(p, way) may
/// keep.
template <class W, class Put>
std::pair<std::size_t, std::size_t> lay_ways(const LiveBoard& b, const Seats& seats, Put&& put) noexcept {
  std::size_t numbers = 0, parts = 0;
  for (int p = 0; p < seats.count / kSeats; ++p) {
    if (p % OwnBlocks::kChunkPacks == 0) parts = (parts + kLine - 1) / kLine * kLine;
    const auto [first, count] = points_of(b, seats, p);
    const la::DenseStrips reads(kSeats, count);
    put(p, W{first, reads, numbers, parts});
    numbers += reads.numbers(), parts += static_cast<std::size_t>(count);
  }
  return {numbers, parts};
}

}  // namespace

/// The parts' bytes and the arrays'.
std::size_t LiveBody::required_bytes(const LiveBoard& b, int ahead) noexcept {
  const std::size_t modes = LiveBlocks::required_bytes(b, ahead), own = OwnBlocks::required_bytes(b, ahead);
  if (modes == 0 || own == 0) return 0;
  const Seats seats(b);
  if (!on_one_run(b, seats)) return 0;
  LiveBody none;  // only the types of its arrays are asked for
  Sizes z = lay_out(b, none.run_);
  z.seats = at(seats.count);
  std::tie(z.w, z.parts) = lay_ways<Way>(b, seats, [](int, const Way&) noexcept {});
  CountArrays count{modes + own + Arena::kAlign};
  none.each_array(z, count);
  return count.bytes;
}

/// The parts, W, C.
Status LiveBody::init(Arena& arena, const LiveBoard& b, int ahead) noexcept {
  built_ = ready_ = false;
  if (required_bytes(b, ahead) == 0) return Status::invalid_argument;
  if (const Status s = board_.init(arena, b, ahead); s != Status::ok) return s;
  if (const Status s = own_.init(arena, b, ahead); s != Status::ok) return s;
  const Seats seats(b);
  Sizes z = lay_out(b, run_);
  z.seats = at(seats.count);
  std::tie(z.w, z.parts) = lay_ways<Way>(b, seats, [](int, const Way&) noexcept {});
  each_array(z, TakeArrays{arena});
  if (arena.failed()) return Status::out_of_memory;
  ends_ = LiveBoard::kDirections * b.strings();
  half_ = la::SymmetricStrips(b.rows());
  sample_s_ = 1.0 / b.fs();
  // What fills up is zero and stays so.
  for (std::span<double> x : {c_, s_, solution_, z_, row_, point_, mixed_, pull_, x_})
    std::fill(x.begin(), x.end(), 0.0);
  (void)lay_ways<Way>(b, seats, [&](int p, const Way& way) noexcept {
    way_[at(p)] = way;
    for (int j = 0; j < way.reads.columns(); ++j)
      for (int i = 0; i < kSeats; ++i)
        w_[way.weight + way.reads.place(i, j)] = read_of(b, seats.end[p * kSeats + i], way.point + j);
  });
  std::size_t same = 0, other = 0;
  for (int k = 0; k < kRuns; ++k) {
    const LiveRun x = b.run(k);
    const Run& y = run_[k];
    for (int i = 0, n = 0; y.rows > 0 && i < x.points; ++i) {
      const int row = row_itself(x, i);
      const auto point = static_cast<std::uint16_t>(x.point + i);
      if (row >= 0) {
        same_[same++] = {point, static_cast<std::uint16_t>(x.row + row)};
        continue;
      }
      for (int j = 0; j < x.rows; ++j) c_[y.c + y.reads.place(n, j)] = x.weight[at(i * x.rows + j)];
      other_[other++] = {point, static_cast<std::uint16_t>(y.first + n++)};
    }
  }
  built_ = true;
  clear();
  return Status::ok;
}

/// First the sets, then the rows, which need them.
Status LiveBody::take_strings(const double* z) noexcept {
  if (!built_) return Status::invalid_argument;
  bool same = ready_;
  for (int i = 0; i < ends_; ++i) {
    if (!(z[i] >= 0.0) || !std::isfinite(z[i])) {
      ready_ = false;
      return Status::invalid_argument;
    }
    same = same && z_[seat(i)] == z[i];
  }
  if (same) return Status::ok;
  ready_ = false;
  for (int i = 0; i < ends_; ++i) z_[seat(i)] = z[i];
  if (!solve_sets() || !solve_rows()) return Status::unstable;
  ready_ = true;
  return Status::ok;
}

/// M = (1 + Z Y)^-1, column by column, and Q = M Z.
bool LiveBody::solve_sets() noexcept {
  const int packs = static_cast<int>(z_.size()) / kSeats;
  for (int s = 0; s < packs * kLanes; ++s) {
    double a[kStrings * kStrings], z[kStrings], m[kStrings][kStrings];
    int pivot[kStrings];
    for (int i = 0; i < kStrings; ++i) {
      z[i] = z_[at(OwnBlocks::seat_of(s, i))];
      for (int j = 0; j < kStrings; ++j)
        a[i * kStrings + j] = (i == j ? 1.0 : 0.0) + z[i] * own_.answer(s, i, j);
    }
    if (!la::lu_factor(a, kStrings, pivot)) return false;
    for (int j = 0; j < kStrings; ++j) {
      double x[kStrings] = {};
      x[j] = 1.0;
      la::lu_solve(a, pivot, kStrings, x);
      for (int i = 0; i < kStrings; ++i) m[i][j] = x[i];
    }
    const std::size_t first = at(s / kLanes * kStrings * kSeats + s % kLanes);
    for (int i = 0; i < kStrings; ++i)
      for (int j = 0; j < kStrings; ++j) {
        const std::size_t n = first + at((i * kStrings + j) * kLanes);
        m_[n] = m[i][j];
        q_[n] = 0.5 * (m[i][j] * z[j] + m[j][i] * z[i]);
      }
  }
  return true;
}

/// The most that M_0 S may be, by the sum of a row's numbers without their signs: how many times over the
/// strings' answer to a move of the rows moves them back. A sample's solution is a difference of numbers that
/// are so much larger than itself, and its rounding grows with the square: 2^-52 1000^2 is 2e-10. (The board
/// of record has 4 for strings of 316 N s/m, more than any real one, and never more than 16.)
constexpr double kMostAnswer = 1000.0;

/// B column by column, as a sample goes from the rows to the ends; S = B^T Q B; then (1 + M_0 S) H = M_0.
bool LiveBody::solve_rows() noexcept {
  const int n = board_.rows();
  const std::size_t rows = at(n), seats = z_.size();
  double* const b = plan_.data();       // [rows][seats]
  double* const qb = b + rows * seats;  // the same of Q B
  double* const s = qb + rows * seats;  // [rows][rows]
  double* const a = s + rows * rows;    // the same
  double* const x = a + rows * rows;    // [rows]
  for (int r = 0; r < n; ++r) {
    double* const u = row_.data();
    std::fill_n(u, half_.rows(), 0.0);
    u[r] = 1.0;
    double* const to = b + at(r) * seats;
    to_points(u);
    for (std::size_t p = 0; p < way_.size(); ++p) to_ends(static_cast<int>(p), to + p * kSeats);
    u[r] = 0.0;
    for (std::size_t p = 0; p < seats / kSeats; ++p)
      for (std::size_t i = 0; i < kStrings; ++i)
        for (std::size_t l = 0; l < kLanes; ++l) {
          double y = 0.0;
          for (std::size_t j = 0; j < kStrings; ++j)
            y = fmadd(q_[((p * kStrings + i) * kStrings + j) * kLanes + l], to[p * kSeats + j * kLanes + l],
                      y);
          qb[at(r) * seats + p * kSeats + i * kLanes + l] = y;
        }
  }
  for (std::size_t i = 0; i < rows; ++i)
    for (std::size_t j = 0; j < rows; ++j) {
      double y = 0.0;
      for (std::size_t k = 0; k < seats; ++k) y = fmadd(b[i * seats + k], qb[j * seats + k], y);
      s[i * rows + j] = y;
    }
  for (const Run& run : run_)
    for (int i = 0; i < run.rows; ++i)
      for (int j = 0; j < run.rows; ++j) {
        const std::size_t r = at(run.row + i), c = at(run.row + j);
        s_[run.s + run.strings.place(i, j)] = 0.5 * (s[r * rows + c] + s[c * rows + r]);
      }
  for (std::size_t i = 0; i < rows; ++i) {
    double most = 0.0;
    for (std::size_t j = 0; j < rows; ++j) {
      const double one = i == j ? 1.0 : 0.0;
      double y = one;
      for (std::size_t k = 0; k < rows; ++k)
        y = fmadd(board_.answer(static_cast<int>(i), static_cast<int>(k)), s[k * rows + j], y);
      a[i * rows + j] = y;
      most += std::fabs(y - one);
    }
    if (!(most <= kMostAnswer)) return false;
  }
  if (!la::lu_factor(a, n, pivot_.data())) return false;
  for (double& y : solution_) y = 0.0;
  bool finite = true;
  for (int j = 0; j < n; ++j) {
    for (int i = 0; i < n; ++i) x[i] = board_.answer(i, j);
    la::lu_solve(a, pivot_.data(), n, x);
    // An entry off the diagonal comes twice, from column i and from column j: half of each.
    for (int i = 0; i < n; ++i) {
      half_.add_to(solution_.data(), i, j, i == j ? x[i] : 0.5 * x[i]);
      finite = finite && std::isfinite(x[i]);
    }
  }
  return finite;
}

// ===========================================================================================================
// The state
// ===========================================================================================================

/// Modes, sums and speeds.
void LiveBody::clear() noexcept BDSM_NONBLOCKING {
  board_.clear();
  own_.clear();
  start_here();
}

/// The rows' part of the ends' speeds, and the own modes'.
void LiveBody::start_here() noexcept BDSM_NONBLOCKING {
  own_.start_here();
  to_points(board_.flows());
  for (std::size_t p = 0; p < way_.size(); ++p) to_ends(static_cast<int>(p), &rigid_[p * kSeats]);
  for (std::size_t i = 0; i < flow_.size(); ++i) {
    flow_[i] = rigid_[i] + own_.flows()[i];
    move_[i] = force_[i] = 0.0;
  }
}

/// Both parts' modes, and the scale from the forces on the ends.
BoardSampleAudit LiveBody::audit_sample() const noexcept BDSM_NONBLOCKING {
  const ModesNow rows = board_.now(), own = own_.now();
  BoardSampleAudit a;
  a.energy = rows.energy + own.energy;
  a.dissipated = rows.lost + own.lost;
  for (std::size_t i = 0; i < force_.size(); ++i) {
    const double most = std::fmax(std::fabs(flow_[i]), std::fabs(flow_[i] - move_[i]));
    a.gross_work = fmadd(sample_s_ * std::fabs(force_[i]), most, a.gross_work);
  }
  return a;
}

// ===========================================================================================================
// A sample
// ===========================================================================================================

/// Run by run: copies of rows, and mixtures of them.
void LiveBody::to_points(const double* u) noexcept BDSM_NONBLOCKING {
  for (const Run& run : run_)
    if (run.reads.rows() > 0) run.reads.times(&c_[run.c], u + run.row, &mixed_[at(run.first)]);
  for (const Pair& p : same_) point_[p.point] = u[p.with];
  for (const Pair& p : other_) point_[p.point] = mixed_[p.with];
}

/// The forces on the points first, from pack after pack; then the same way back. Rows that no string reads
/// get nothing.
void LiveBody::to_rows(double* y) noexcept BDSM_NONBLOCKING {
  std::fill(point_force_.begin(), point_force_.end(), 0.0);
  for (const Way& way : way_)
    for (int j = 0; j < way.reads.columns(); ++j) point_force_[at(way.point + j)] += part_[way.part + at(j)];
  for (const Pair& p : other_) mixed_[p.with] = point_force_[p.point];
  std::fill_n(y, half_.rows(), 0.0);
  for (const Run& run : run_)
    if (run.reads.rows() > 0) run.reads.transposed(&c_[run.c], &mixed_[at(run.first)], y + run.row);
  for (const Pair& p : same_) y[p.with] += point_force_[p.point];
}

/// Each run's rows by themselves.
void LiveBody::add_strings(const double* d, double* y) noexcept BDSM_NONBLOCKING {
  for (const Run& run : run_) {
    if (run.rows == 0) continue;
    run.strings.times(&s_[run.s], d + run.row, springs_.data());
    for (int j = 0; j < run.rows; ++j) y[run.row + j] += springs_[at(j)];
  }
}

namespace {

/// The widest vector for the four sets of a pack, and its numbers.
using Vec = simd::vec<double, simd::chunk_width<double, OwnBlocks::kLanes>()>;
constexpr int kW = Vec::width;

/// For four sets at a time: string i's sum over its set's strings j of m_ij x_j, j ascending. m: the pack's
/// matrices, row by row; l: the vector's first lane.
Vec of_set(const double* m, int i, int l, const Vec (&x)[kStrings]) noexcept BDSM_NONBLOCKING {
  Vec s = simd::mul(Vec::load(m + i * kStrings * OwnBlocks::kLanes + l), x[0]);
  for (int j = 1; j < kStrings; ++j)
    s = simd::fmadd(Vec::load(m + (i * kStrings + j) * OwnBlocks::kLanes + l), x[j], s);
  return s;
}

}  // namespace

/// The product with the pack's part of W.
void LiveBody::to_ends(int p, double* s) const noexcept BDSM_NONBLOCKING {
  const Way& way = way_[at(p)];
  way.reads.times(w_.data() + way.weight, point_.data() + way.point, s);
}

/// Steps 1 and 2: the strings' pull if the rows kept their speed, and what that is at the points.
void LiveBody::gather(int c, const double* r) noexcept BDSM_NONBLOCKING {
  own_.free_moves(c, own_free_.data());
  for (int p = c * OwnBlocks::kChunkPacks; p < (c + 1) * OwnBlocks::kChunkPacks; ++p) {
    const std::size_t first = at(p * kSeats);
    for (int l = 0; l < kLanes; l += kW) {
      Vec pull[kStrings];
      for (int i = 0; i < kStrings; ++i) {
        const std::size_t n = first + at(i * kLanes + l);
        pull[i] = simd::fmadd(Vec::load(&z_[n]), Vec::load(&own_free_[n]), Vec::load(r + n));
      }
      for (int i = 0; i < kStrings; ++i)
        simd::store(&x_[first + at(i * kLanes + l)], of_set(&m_[first * at(kStrings)], i, l, pull));
    }
    const Way& way = way_[at(p)];
    way.reads.transposed(w_.data() + way.weight, &x_[first], part_.data() + way.part);
  }
}

/// Steps 3 to 5. a becomes du, and y becomes f.
void LiveBody::solve() noexcept BDSM_NONBLOCKING {
  const std::size_t rows = at(half_.rows());
  double *const a = row_.data(), *const y = a + rows, *const all = y + rows, *const moved = all + rows;
  to_rows(y);
  board_.free_moves(a);
  std::copy_n(y, rows, all);
  add_strings(a, all);
  // moved = -H (y + S a): by how much the forces change the rows' speeds.
  std::fill(answers_.begin(), answers_.end(), 0.0);
  double* const answers = answers_.data();
  const double* const from = all;
  for (int s = 0; s < half_.strips(); ++s) half_.add<1>(s, solution_.data(), &from, &answers);
  std::fill_n(moved, rows, 0.0);
  half_.finish(answers, moved);
  for (std::size_t j = 0; j < rows; ++j) moved[j] = -moved[j], a[j] += moved[j];
  add_strings(a, y);
  for (std::size_t j = 0; j < rows; ++j) y[j] = -y[j];
  board_.push_now(y, moved);
  own_.solved();
  to_points(board_.flows());
}

/// Steps 6 and 7: the forces on the ends, the own modes, and what the ends do under both.
void LiveBody::spread(int c) noexcept BDSM_NONBLOCKING {
  const std::size_t begins = at(c * kChunkSeats), ends = begins + kChunkSeats;
  for (std::size_t first = begins; first < ends; first += kSeats) {
    alignas(64) double rigid[kSeats];
    to_ends(static_cast<int>(first / kSeats), rigid);
    for (int l = 0; l < kLanes; l += kW) {
      Vec d[kStrings];
      for (int i = 0; i < kStrings; ++i) {
        const int n = i * kLanes + l;
        const Vec now = Vec::load(rigid + n);
        d[i] = simd::sub(now, Vec::load(&rigid_[first + at(n)]));
        simd::store(&rigid_[first + at(n)], now);
      }
      for (int i = 0; i < kStrings; ++i) {
        const std::size_t n = first + at(i * kLanes + l);
        const Vec pull = simd::add(Vec::load(&x_[n]), of_set(&q_[first * at(kStrings)], i, l, d));
        simd::store(&force_[n], simd::neg(pull));
      }
    }
  }
  own_.push_now(c, force_.data());
  const double* const own = own_.flows();
  for (std::size_t n = begins; n < ends; n += at(kW)) {
    const Vec v = simd::add(Vec::load(&rigid_[n]), Vec::load(own + n));
    simd::store(&move_[n], simd::sub(v, Vec::load(&flow_[n])));
    simd::store(&flow_[n], v);
  }
}

}  // namespace bdsm
