// -- Assemblies / LiveBlocks: the tables, and what is done once in a block ----------------------------------
// OBJECT:    how LiveBlocks lays a board out in units and panels, the tables of what a push does d samples
//            later, the free speeds in closed form; and the ends of a pass: the forces on a band's patterns,
//            the units' shares added up at the rows, the books, the modes brought up to date.
// INVARIANT: the tables hold what the step of the engine's bank gives, stepped here from a unit push and from
//            a unit place and speed, so there is no second formula for a mode; every sum has one fixed order.
// ENFORCED:  test: test_live_blocks.cpp (against the bank, in which none of these tables exist).
// SEE:       live_blocks.hpp (the overview, the names); live_board.hpp (bands, patterns, rows);
//            la/symmetric_strips.hpp (where a table's numbers lie); ADR-0012 A.2.

#include "bdsm/assemblies/live_blocks.hpp"

namespace bdsm {

namespace live_blocks_detail {

namespace {

/// One sample of a mode that nobody pushes: ModalBank's step without its last term.
void free_step(const ModeCoeffs& c, double h, double& q, double& v) noexcept {
  const double v1 = v + fmadd(-c.c_q, fmadd(h, v, q), -c.delta * v);
  q = fmadd(h, v + v1, q);
  v = v1;
}

}  // namespace

std::size_t lag_scratch(const LiveBoard& b) noexcept {
  std::size_t most = 0;
  for (int i = 0; i < b.bands(); ++i) {
    const LiveBand x = b.band(i);
    const auto patterns = static_cast<std::size_t>(x.patterns), modes = static_cast<std::size_t>(x.modes);
    most = std::max(most, patterns * patterns + static_cast<std::size_t>(b.rows()) * patterns + 2 * modes);
  }
  return most;
}

void make_lags(const LiveBoard& b, int lags, const la::SymmetricStrips& strips, int listening,
               double* scratch, double* lag, double* heard) noexcept {
  const int rows = b.rows();
  const auto size = static_cast<std::size_t>(lags);
  for (std::size_t i = 0; i < size * strips.numbers(); ++i) lag[i] = 0.0;
  for (std::size_t i = 0; i < size * static_cast<std::size_t>(strips.rows() * listening); ++i) heard[i] = 0.0;
  const double h = 0.5 / b.fs();
  for (int a = 0; a < b.bands(); ++a) {
    const LiveBand x = b.band(a);
    const int patterns = x.patterns;
    double* const y = scratch;                  // [patterns][patterns]: their answers to pushes on each other
    double* const z = y + patterns * patterns;  // [rows][patterns]: the patterns' answers to pushes on rows
    double* const q = z + rows * patterns;      // every mode's place and speed after a unit push
    double* const v = q + x.modes;
    const auto row = [&](int r) noexcept { return x.row_weight.data() + r * patterns; };
    for (int n = 0; n < x.modes; ++n) v[n] = b.mode(x.first + n).y0, q[n] = h * v[n];
    for (int d = 0; d < lags; ++d) {
      if (d > 0)
        for (int n = 0; n < x.modes; ++n) free_step(b.mode(x.first + n), h, q[n], v[n]);
      // 1. Between the patterns: the sum over the modes of g v g^T, one half and its mirror image.
      for (int i = 0; i < patterns * patterns; ++i) y[i] = 0.0;
      for (int n = 0; n < x.modes; ++n) {
        const double* const g = x.weight.data() + n * patterns;
        for (int p = 0; p < patterns; ++p) {
          const double w = v[n] * g[p];
          double* const to = y + p * patterns;
          for (int s = 0; s <= p; ++s) to[s] = fmadd(w, g[s], to[s]);
        }
      }
      for (int p = 0; p < patterns; ++p)
        for (int s = 0; s < p; ++s) y[s * patterns + p] = y[p * patterns + s];
      // 2. A push on row j pushes the patterns that move it, and row i moves with its own.
      double* const m = lag + static_cast<std::size_t>(d) * strips.numbers();
      for (int j = 0; j < rows; ++j) {
        double* const to = z + j * patterns;
        for (int p = 0; p < patterns; ++p) to[p] = 0.0;
        for (int s = 0; s < patterns; ++s)
          if (const double w = row(j)[s]; w != 0.0)
            for (int p = 0; p < patterns; ++p) to[p] = fmadd(w, y[s * patterns + p], to[p]);
        for (int i = j; i < rows; ++i) {
          double c = 0.0;
          for (int p = 0; p < patterns; ++p) c = fmadd(row(i)[p], to[p], c);
          strips.add_to(m, i, j, c);
        }
      }
      // 3. The listening rows read the modes themselves.
      for (int l = 0; l < 2 * b.mics(); ++l) {
        for (int p = 0; p < patterns; ++p) z[p] = 0.0;
        for (int n = 0; n < x.modes; ++n) {
          const Listening e = listening_to(b, l / 2, x.first + n);
          const double w = v[n] * (l % 2 == 0 ? e.now : e.before);
          const double* const g = x.weight.data() + n * patterns;
          for (int p = 0; p < patterns; ++p) z[p] = fmadd(w, g[p], z[p]);
        }
        for (int j = 0; j < rows; ++j) {
          double& c = heard[(d * strips.rows() + j) * listening + l];
          for (int p = 0; p < patterns; ++p) c = fmadd(row(j)[p], z[p], c);
        }
      }
    }
  }
}

}  // namespace live_blocks_detail

using namespace live_blocks_detail;

// ===========================================================================================================
// Building
// ===========================================================================================================

namespace {

/// Go through the units that a band of `modes` modes is cut into: op(a unit's first mode, how many it has).
/// As few as hold them, all about as large, each a whole number of lanes but for the band's end.
template <class Op>
void each_unit(int modes, Op&& op) noexcept {
  const int lanes = padded(modes, kLane) / kLane, units = padded(lanes, kUnit / kLane) / (kUnit / kLane);
  for (int u = 0, lane = 0; u < units; ++u) {
    const int n = lanes / units + (u < lanes % units ? 1 : 0), first = lane * kLane;
    lane += n;
    op(first, (lane * kLane < modes ? lane * kLane : modes) - first);
  }
}

/// The rows that patterns p, ..., p + width - 1 of a band move, from the first to the last.
RowPanel rows_of(const LiveBand& x, int rows, int p, int width) noexcept {
  RowPanel y;
  int end = 0;
  y.row = rows;
  for (int r = 0; r < rows; ++r)
    for (int s = p; s < p + width && s < x.patterns; ++s)
      if (x.row_weight[static_cast<std::size_t>(r * x.patterns + s)] != 0.0)
        y.row = std::min(y.row, r), end = r + 1;
  y.rows = std::max(end - y.row, 0);
  if (y.rows == 0) y.row = 0;
  return y;
}

}  // namespace

LiveBlocks::Sizes LiveBlocks::sizes(const LiveBoard& b) noexcept {
  Sizes z;
  z.strips = la::SymmetricStrips(b.rows());
  z.listening = padded(2 * b.mics(), kLane);
  for (int i = 0; i < b.bands(); ++i) {
    const LiveBand x = b.band(i);
    const int patterns = padded(x.patterns, kLane);
    z.patterns += at(patterns);
    each_panel(patterns, [&](int p, int w) noexcept {
      ++z.panels;
      z.row_weights += at(rows_of(x, b.rows(), p, w).rows) * at(w);
    });
    each_unit(x.modes, [&](int, int own) noexcept {
      const int modes = padded(own, kLane);
      ++z.units;
      z.columns += at(modes) * at(kColumns);
      z.reach += at(modes) * at(kReach);
      z.weights += at(modes) * at(patterns + z.listening);
      z.share += at(patterns + z.listening) * kB;
    });
  }
  return z;
}

std::size_t LiveBlocks::required_bytes(const LiveBoard& b, int ahead) noexcept {
  if (!b.ready() || ahead < 0 || ahead > 1) return 0;
  const Sizes z = sizes(b);
  const std::size_t bands = at(b.bands()), rows = at(z.strips.rows()), lags = kB * at(1 + ahead);
  const std::size_t heard = rows + at(z.listening), pending = z.strips.answers() + at(z.listening);
  const auto numbers = [](std::size_t n) noexcept { return Arena::bytes_for<double>(n); };

  return Arena::bytes_for<BandAt>(bands) + Arena::bytes_for<Unit>(z.units) +
         Arena::bytes_for<RowPanel>(z.panels) + numbers(z.row_weights) + numbers(z.columns) +
         numbers(z.reach) + numbers(z.weights) + numbers(z.patterns * kB) + numbers(z.share) +
         Arena::bytes_for<Books>(z.units) + numbers(bands * heard * kB) + 2 * numbers(2 * rows * kB) +
         numbers(2 * kB * heard) + numbers(2 * kB * pending) + numbers(z.strips.answers()) +
         numbers(lags * z.strips.numbers()) + numbers(lags * rows * at(z.listening)) + 2 * numbers(heard) +
         numbers(rows) + numbers(at(b.mics())) + numbers(lag_scratch(b)) + Arena::kAlign;
}

Status LiveBlocks::init(Arena& arena, const LiveBoard& b, int ahead) noexcept {
  ready_ = false;
  if (!b.ready() || ahead < 0 || ahead > 1) return Status::invalid_argument;
  // 1. The memory.
  const Sizes z = sizes(b);
  rows_ = b.rows(), modes_ = b.modes(), mics_ = b.mics(), ahead_ = ahead;
  strips_ = z.strips, listening_ = z.listening;
  heard_ = filled() + at(listening_), pending_ = strips_.answers() + at(listening_);
  h_ = 0.5 / b.fs();
  const std::size_t bands = at(b.bands()), lags = kB * at(1 + ahead);

  band_ = arena.alloc<BandAt>(bands);
  unit_ = arena.alloc<Unit>(z.units);
  row_panel_ = arena.alloc<RowPanel>(z.panels);
  row_weight_ = arena.alloc<double>(z.row_weights);
  column_ = arena.alloc<double>(z.columns);
  reach_ = arena.alloc<double>(z.reach);
  weight_ = arena.alloc<double>(z.weights);
  pattern_push_ = arena.alloc<double>(z.patterns * kB);
  share_ = arena.alloc<double>(z.share);
  books_ = arena.alloc<Books>(z.units);
  band_sum_ = arena.alloc<double>(bands * heard_ * kB);

  by_row_ = arena.alloc<double>(2 * filled() * kB);
  by_sample_ = arena.alloc<double>(2 * filled() * kB);
  free_ = arena.alloc<double>(2 * kB * heard_);
  sum_ = arena.alloc<double>(2 * kB * pending_);
  answer_ = arena.alloc<double>(strips_.answers());
  lag_ = arena.alloc<double>(lags * strips_.numbers());
  heard_lag_ = arena.alloc<double>(lags * filled() * at(listening_));
  now_ = arena.alloc<double>(heard_);
  speed_ = arena.alloc<double>(heard_);
  move_ = arena.alloc<double>(filled());
  pressure_ = arena.alloc<double>(at(mics_));
  const std::span<double> scratch = arena.alloc<double>(lag_scratch(b));
  if (arena.failed()) return Status::out_of_memory;
  // 2. The bands and their units, one after the other.
  Unit u;  // where the next one's numbers begin
  std::size_t patterns = 0, panel = 0, row_weight = 0;
  int p = 0;
  for (int i = 0; i < b.bands(); ++i) {
    const LiveBand x = b.band(i);
    BandAt& to = band_[at(i)];
    to = {padded(x.patterns, kLane), p, 0, panel, patterns * kB, at(i) * heard_ * kB};
    patterns += at(to.patterns);
    each_panel(to.patterns, [&](int first, int w) noexcept {
      RowPanel y = rows_of(x, rows_, first, w);
      y.weight = row_weight;
      for (int r = 0; r < y.rows; ++r)
        for (int s = first; s < first + w; ++s)
          row_weight_[row_weight++] = s < x.patterns ? x.row_weight[at((y.row + r) * x.patterns + s)] : 0.0;
      row_panel_[panel++] = y;
    });
    each_unit(x.modes, [&](int first, int own) noexcept {
      u.band = i, u.first = x.first + first, u.own = own, u.modes = padded(own, kLane);
      unit_[at(p++)] = u;
      ++to.units;
      fill(b, x, u);
      u.column += at(u.modes) * at(kColumns);
      u.reach += at(u.modes) * at(kReach);
      u.weight += at(u.modes) * at(to.patterns + listening_);
      u.share += at(to.patterns + listening_) * kB;
    });
  }
  // 3. What a push does later.
  make_lags(b, static_cast<int>(lags), strips_, listening_, scratch.data(), lag_.data(), heard_lag_.data());
  for (double& x : by_sample_) x = 0.0;  // the rows that fill it up stay so
  for (double& x : by_row_) x = 0.0;
  ready_ = true;
  clear();
  return Status::ok;
}

/// A unit's columns, free speeds and panels, for its modes of band x; what fills it up is zero.
void LiveBlocks::fill(const LiveBoard& b, const LiveBand& x, const Unit& u) noexcept {
  const std::size_t modes = at(u.modes);
  double* const c = &column_[u.column];
  double* const f = &reach_[u.reach];
  double* const w = &weight_[u.weight];
  const int patterns = band_[at(u.band)].patterns, all = patterns + listening_;
  for (std::size_t i = 0; i < modes * at(kColumns); ++i) c[i] = 0.0;
  for (std::size_t i = 0; i < modes * at(kReach); ++i) f[i] = 0.0;
  for (std::size_t i = 0; i < modes * at(all); ++i) w[i] = 0.0;
  for (int i = 0; i < u.own; ++i) {
    const std::size_t n = at(i);
    const ModeCoeffs& k = b.mode(u.first + i);
    c[at(kNcq) * modes + n] = -k.c_q, c[at(kNdk) * modes + n] = -k.delta, c[at(kY0) * modes + n] = k.y0;
    c[at(kLossT) * modes + n] = 2.0 * h_ * k.damping;
    c[at(kHalfM) * modes + n] = 0.5 * k.mass, c[at(kHalfK) * modes + n] = 0.5 * k.stiffness;
    // The free speed d samples on, from a unit place and from a unit speed.
    double q0 = 1.0, v0 = 0.0, q1 = 0.0, v1 = 1.0;
    for (std::size_t d = 0; d < 2 * kB; ++d) {
      free_step(k, h_, q0, v0);
      free_step(k, h_, q1, v1);
      double* const to = f + n * at(kReach) + d / kB * 2 * kB + d % kB;
      to[0] = v0, to[kB] = v1;
    }
    // The weights: the patterns' panels, then the listening rows', each [modes][its width].
    const double* const g = &x.weight[at(u.first - x.first + i) * at(x.patterns)];
    each_panel(patterns, [&](int r, int width) noexcept {
      for (int s = 0; s < width && r + s < x.patterns; ++s)
        w[at(r) * modes + n * at(width) + at(s)] = g[r + s];
    });
    each_panel(listening_, [&](int r, int width) noexcept {
      for (int s = 0; s < width && r + s < 2 * mics_; ++s) {
        const Listening e = listening_to(b, (r + s) / 2, u.first + i);
        w[at(patterns + r) * modes + n * at(width) + at(s)] = (r + s) % 2 == 0 ? e.now : e.before;
      }
    });
  }
}

// ===========================================================================================================
// The state at a block's edge
// ===========================================================================================================

void LiveBlocks::clear() noexcept BDSM_NONBLOCKING {
  for (const Unit& u : unit_) {
    double* const c = &column_[u.column];
    for (std::size_t n = 0; n < at(u.modes); ++n)
      c[at(kQ) * at(u.modes) + n] = c[at(kV) * at(u.modes) + n] = 0.0;
  }
  for (std::span<double> x : {free_, speed_, now_, move_, pressure_})
    for (double& y : x) y = 0.0;
  audit_ = {};
  restart();
}

void LiveBlocks::restart() noexcept BDSM_NONBLOCKING {
  next_ = block_ = 0;
  m_ = 0;
  passed_ = false;
  for (double& x : sum_) x = 0.0;
}

void LiveBlocks::settle() noexcept BDSM_NONBLOCKING {
  // The blocks of pushes that the passes so far have not reached.
  const std::int64_t last_pass = passed_ ? next_ : next_ - 1;
  for (std::int64_t t = last_pass > ahead_ ? last_pass - ahead_ : 0; t < next_; ++t) {
    for (int b = 0; b < bands(); ++b) prepare(b, slot(t));
    for (int p = 0; p < units(); ++p) take<false>(p);
  }
  restart();
}

const double* LiveBlocks::column_of(int n, int column) const noexcept {
  std::size_t p = 0;
  while (n >= unit_[p].first + unit_[p].own) ++p;
  const Unit& u = unit_[p];
  return &column_[u.column + at(column * u.modes + n - u.first)];
}

void LiveBlocks::put(int n, double q, double v) noexcept {
  column_[static_cast<std::size_t>(column_of(n, kQ) - column_.data())] = q;
  column_[static_cast<std::size_t>(column_of(n, kV) - column_.data())] = v;
}

void LiveBlocks::speeds_from_modes() noexcept BDSM_NONBLOCKING {
  // As in a pass, with the present speed in the place of the four free ones.
  for (const Unit& u : unit_) {
    const double* const v = &column_[u.column + at(kV * u.modes)];
    alignas(64) double nu[kUnit * live_blocks_detail::kB];
    for (int n = 0; n < u.modes; ++n)
      for (int m = 0; m < live_blocks_detail::kB; ++m) nu[n * live_blocks_detail::kB + m] = v[n];
    share(u, nu);
  }
  for (int b = 0; b < bands(); ++b) finish(b);
  for (double& y : speed_) y = 0.0;
  for (const BandAt& x : band_)
    for (std::size_t i = 0; i < heard_; ++i) speed_[i] += band_sum_[x.sum + i * kB];
}

// ===========================================================================================================
// The pass's first and last pieces
// ===========================================================================================================

void LiveBlocks::prepare(int b, std::size_t from) noexcept BDSM_NONBLOCKING {
  const BandAt& x = band_[at(b)];
  const double* const f = &by_row_[from * filled() * kB];
  double* const e = &pattern_push_[x.push];
  for (std::size_t i = 0; i < at(x.patterns) * kB; ++i) e[i] = 0.0;
  const RowPanel* y = &row_panel_[x.panel];
  each_panel(x.patterns, [&](int p, int w) noexcept BDSM_NONBLOCKING {
    gather(w, &row_weight_[y->weight], f + y->row * live_blocks_detail::kB, y->rows,
           e + p * live_blocks_detail::kB);
    ++y;
  });
}

void LiveBlocks::finish(int b) noexcept BDSM_NONBLOCKING {
  const BandAt& x = band_[at(b)];
  // 1. The units' shares into the first one's place: the patterns, then the listening rows.
  const std::size_t count = at(x.patterns + listening_) * kB;
  double* const sum = &share_[unit_[at(x.unit)].share];
  for (int p = x.unit + 1; p < x.unit + x.units; ++p) {
    const double* const s = &share_[unit_[at(p)].share];
    for (std::size_t i = 0; i < count; i += at(kW))
      simd::store(sum + i, simd::add(Vec::load(sum + i), Vec::load(s + i)));
  }
  // 2. How fast the rows move with the patterns.
  double* const to = &band_sum_[x.sum];
  for (std::size_t i = 0; i < filled() * kB; ++i) to[i] = 0.0;
  const RowPanel* y = &row_panel_[x.panel];
  each_panel(x.patterns, [&](int p, int w) noexcept BDSM_NONBLOCKING {
    scatter(w, &row_weight_[y->weight], sum + p * live_blocks_detail::kB, y->rows,
            to + y->row * live_blocks_detail::kB);
    ++y;
  });
  for (std::size_t i = 0; i < at(listening_) * kB; ++i) to[filled() * kB + i] = sum[at(x.patterns) * kB + i];
}

void LiveBlocks::join() noexcept BDSM_NONBLOCKING {
  double* const f = &free_[slot(next_) * kB * heard_];
  for (std::size_t i = 0; i < heard_; ++i) {
    Vec y[kJ];
    for (Vec& z : y) z = Vec::zero();
    for (const BandAt& x : band_)
      for (int j = 0; j < kJ; ++j) y[j] = simd::add(y[j], Vec::load(&band_sum_[x.sum + i * kB + at(j * kW)]));
    double by_sample[kB];
    for (int j = 0; j < kJ; ++j) simd::store(by_sample + j * kW, y[j]);
    for (std::size_t m = 0; m < kB; ++m) f[m * heard_ + i] = by_sample[m];
  }
  passed_ = true;
}

void LiveBlocks::close_books() noexcept BDSM_NONBLOCKING {
  audit_ = {};
  if (next_ <= ahead_) return;
  for (const Books& b : books_)
    audit_.before += b.before, audit_.after += b.after, audit_.dissipated += b.lost;
  const double* const w = work_[slot(next_ - 1 - ahead_)];
  audit_.port_work = w[0], audit_.gross_work = w[1];
}

}  // namespace bdsm
