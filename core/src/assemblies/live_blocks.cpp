// -- Assemblies / LiveBlocks: the tables, and what is done once in a block ----------------------------------
// OBJECT:    how LiveBlocks lays a board out in units and panels, the tables of what a push does d samples
//            later, the free speeds in closed form; and the ends of a pass: the forces on a band's patterns,
//            the units' shares added up at the rows, the books, the modes brought up to date.
// INVARIANT: the tables hold what the step of the engine's bank gives, stepped here from a unit push and from
//            a unit place and speed, in 32 digits, so there is no second formula for a mode and no rounding
//            that adds up from sample to sample; every sum has one fixed order.
// ENFORCED:  test: test_live_blocks.cpp (against the bank, in which none of these tables exist).
// SEE:       live_blocks.hpp (the overview, the names); live_board.hpp (bands, patterns, rows);
//            la/symmetric_strips.hpp (where a table's numbers lie); ADR-0012 A.2.

#include "bdsm/assemblies/live_blocks.hpp"

#include <algorithm>

namespace bdsm {

namespace live_blocks_detail {

/// For the widest band: its patterns' answers, the rows', and four numbers a mode.
std::size_t lag_scratch(const LiveBoard& b) noexcept {
  std::size_t most = 0;
  for (int i = 0; i < b.bands(); ++i) {
    const LiveBand x = b.band(i);
    const auto patterns = static_cast<std::size_t>(x.patterns), modes = static_cast<std::size_t>(x.modes);
    most = std::max(most, patterns * patterns + patterns + 4 * modes);
  }
  return most;
}

namespace {

/// The patterns' answers to pushes on each other, y[p][s]: the sum over the band's modes, which now move with
/// the speeds v, of v g_p g_s.
void between_patterns(const LiveBand& x, const double* v, double* y) noexcept {
  const int patterns = x.patterns;
  for (int i = 0; i < patterns * patterns; ++i) y[i] = 0.0;
  // One half, and then its mirror image.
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
}

/// The rows' answers to pushes on each other, added to the table m: a push on row j pushes the patterns that
/// move it, and row i moves with its own. y: the patterns' answers; z: room for a number each.
void between_rows(const LiveBand& x, int rows, const double* y, double* z, const la::SymmetricStrips& strips,
                  double* m) noexcept {
  const int patterns = x.patterns;
  for (int j = 0; j < rows; ++j) {
    const double* const pushed = x.row_weight.data() + j * patterns;
    for (int p = 0; p < patterns; ++p) z[p] = 0.0;
    for (int s = 0; s < patterns; ++s)
      if (pushed[s] != 0.0)
        for (int p = 0; p < patterns; ++p) z[p] = fmadd(pushed[s], y[s * patterns + p], z[p]);
    for (int i = j; i < rows; ++i) {
      const double* const read = x.row_weight.data() + i * patterns;
      double c = 0.0;
      for (int p = 0; p < patterns; ++p) c = fmadd(read[p], z[p], c);
      strips.add_to(m, i, j, c);
    }
  }
}

/// What a push on each row j is at listening row l, added to heard[j * listening + l]: the listening rows
/// read the modes themselves. v, z: as above.
void at_microphones(const LiveBoard& b, const LiveBand& x, int listening, const double* v, double* z,
                    double* heard) noexcept {
  const int patterns = x.patterns;
  for (int l = 0; l < 2 * b.mics(); ++l) {
    for (int p = 0; p < patterns; ++p) z[p] = 0.0;
    for (int n = 0; n < x.modes; ++n) {
      const Listening e = listening_to(b, l / 2, x.first + n);
      const double w = v[n] * (l % 2 == 0 ? e.now : e.before);
      const double* const g = x.weight.data() + n * patterns;
      for (int p = 0; p < patterns; ++p) z[p] = fmadd(w, g[p], z[p]);
    }
    for (int j = 0; j < b.rows(); ++j) {
      const double* const pushed = x.row_weight.data() + j * patterns;
      double& c = heard[j * listening + l];
      for (int p = 0; p < patterns; ++p) c = fmadd(pushed[p], z[p], c);
    }
  }
}

}  // namespace

/// Band by band: a push of 1 N moves every mode, which then goes on by itself; after each sample, what rows
/// and microphones have of it.
void make_lags(const LiveBoard& b, int lags, const la::SymmetricStrips& strips, int listening,
               double* scratch, double* lag, double* heard) noexcept {
  const std::size_t numbers = strips.numbers(),
                    heard_numbers = static_cast<std::size_t>(strips.rows() * listening);
  const auto count = static_cast<std::size_t>(lags);
  for (std::size_t i = 0; i < count * numbers; ++i) lag[i] = 0.0;
  for (std::size_t i = 0; i < count * heard_numbers; ++i) heard[i] = 0.0;
  const double h = 0.5 / b.fs();
  for (int a = 0; a < b.bands(); ++a) {
    const LiveBand x = b.band(a);
    double* const between = scratch;  // [patterns][patterns]
    double* const z = between + x.patterns * x.patterns;
    // Every mode's speed and place after the push, in 32 digits: the high halves first, then the low ones.
    double* const v = z + x.patterns;
    double* const q = v + 2 * x.modes;
    const auto put = [&x](double* to, int n, la::Dd y) noexcept { to[n] = y.hi, to[x.modes + n] = y.lo; };
    const auto get = [&x](const double* from, int n) noexcept { return la::Dd(from[n], from[x.modes + n]); };
    for (int n = 0; n < x.modes; ++n) {
      const la::Dd pushed = b.mode(x.first + n).y0;
      put(v, n, pushed), put(q, n, pushed * h);
    }
    for (std::size_t d = 0; d < count; ++d) {
      for (int n = 0; d > 0 && n < x.modes; ++n) {
        la::Dd place = get(q, n), speed = get(v, n);
        free_step(b.mode(x.first + n), h, place, speed);
        put(q, n, place), put(v, n, speed);
      }
      between_patterns(x, v, between);
      between_rows(x, b.rows(), between, z, strips, lag + d * numbers);
      at_microphones(b, x, listening, v, z, heard + d * heard_numbers);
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

/// Bands and units are counted as lay_out() makes them.
LiveBlocks::Sizes LiveBlocks::sizes(const LiveBoard& b, int ahead) noexcept {
  Sizes z;
  z.strips = la::SymmetricStrips(b.rows());
  z.listening = padded(2 * b.mics(), kLane);
  z.rows = at(z.strips.rows()), z.mics = at(b.mics());
  z.lags = kB * at(1 + ahead);
  z.bands = at(b.bands());
  z.scratch = lag_scratch(b);
  for (int i = 0; i < b.bands(); ++i) {
    const LiveBand x = b.band(i);
    const int patterns = padded(x.patterns, kLane);
    z.patterns += at(patterns);
    each_panel(patterns, [&](int p, int w) noexcept {
      ++z.panels;
      z.row_weights += at(rows_of(x, b.rows(), p, w).rows) * at(w);
    });
    each_unit(x.modes, [&](int, int own) noexcept {
      const std::size_t modes = at(padded(own, kLane));
      ++z.units;
      z.columns += modes * at(kColumns);
      z.reach += at(1 + ahead) * modes * at(kReach);
      z.weights += modes * at(patterns + z.listening);
      z.share += at(patterns + z.listening) * kB;
    });
  }
  return z;
}

/// What each_array() asks for, in bytes.
std::size_t LiveBlocks::required_bytes(const LiveBoard& b, int ahead) noexcept {
  if (!b.ready() || ahead < 0 || ahead > kMostAhead) return 0;
  std::size_t bytes = Arena::kAlign;
  LiveBlocks none;  // only the types of its arrays are asked for
  none.each_array(sizes(b, ahead), [&bytes]<class T>(const std::span<T>&, std::size_t n) noexcept {
    bytes += Arena::bytes_for<T>(n);
  });
  return bytes;
}

/// Memory, then band after band, then the tables of what a push does later.
Status LiveBlocks::init(Arena& arena, const LiveBoard& b, int ahead) noexcept {
  ready_ = false;
  if (!b.ready() || ahead < 0 || ahead > kMostAhead) return Status::invalid_argument;
  const Sizes z = sizes(b, ahead);
  each_array(z, [&arena]<class T>(std::span<T>& x, std::size_t n) noexcept { x = arena.alloc<T>(n); });
  if (arena.failed()) return Status::out_of_memory;
  rows_ = b.rows(), modes_ = b.modes(), mics_ = b.mics(), ahead_ = ahead;
  strips_ = z.strips, listening_ = z.listening;
  heard_ = z.heard(), pending_ = z.pending();
  h_ = 0.5 / b.fs();

  Next next;
  for (int i = 0; i < b.bands(); ++i) lay_out(b, i, next);
  make_lags(b, static_cast<int>(z.lags), strips_, listening_, scratch_.data(), lag_.data(),
            heard_lag_.data());
  // The rows that fill them up are never written again.
  for (double& x : by_sample_) x = 0.0;
  for (double& x : by_row_) x = 0.0;
  ready_ = true;
  clear();
  return Status::ok;
}

/// Band i behind the bands before it: first P in panels, each with the rows that its patterns move, then the
/// units.
void LiveBlocks::lay_out(const LiveBoard& b, int i, Next& next) noexcept {
  const LiveBand x = b.band(i);
  BandAt& band = band_[at(i)];
  band.patterns = padded(x.patterns, kLane);
  band.unit = static_cast<int>(next.units);
  band.panel = next.panels;
  band.push = next.patterns * kB;
  band.sum = at(i) * heard_ * kB;
  next.patterns += at(band.patterns);
  each_panel(band.patterns, [&](int first, int w) noexcept {
    RowPanel y = rows_of(x, rows_, first, w);
    y.weight = next.row_weights;
    for (int r = y.row; r < y.row + y.rows; ++r)
      for (int s = first; s < first + w; ++s)
        row_weight_[next.row_weights++] = s < x.patterns ? x.row_weight[at(r * x.patterns + s)] : 0.0;
    row_panel_[next.panels++] = y;
  });
  each_unit(x.modes, [&](int first, int own) noexcept {
    Unit& u = next.unit;
    u.band = i, u.first = x.first + first, u.own = own, u.modes = padded(own, kLane);
    unit_[next.units++] = u;
    ++band.units;
    fill(b, x, u);
    u.column += at(u.modes) * at(kColumns);
    u.reach += at(1 + ahead_) * at(u.modes) * at(kReach);
    u.weight += at(u.modes) * at(band.patterns + listening_);
    u.share += at(band.patterns + listening_) * kB;
  });
}

/// P twice, over the rows that each panel's patterns move, and the units' shares added up.
int LiveBlocks::cost_of_band(int b) const noexcept {
  const BandAt& x = band_[at(b)];
  int products = 0;
  const RowPanel* y = &row_panel_[x.panel];
  each_panel(x.patterns, [&](int, int w) noexcept { products += (y++)->rows * w; });
  return kSamples * (2 * products + x.units * (x.patterns + listening_));
}

/// Column by column for the unit's own modes; what fills it up is zero.
void LiveBlocks::fill(const LiveBoard& b, const LiveBand& x, const Unit& u) noexcept {
  const std::size_t modes = at(u.modes);
  double* const c = &column_[u.column];
  double* const f = &reach_[u.reach];
  double* const w = &weight_[u.weight];
  const int patterns = band_[at(u.band)].patterns, all = patterns + listening_;
  for (std::size_t i = 0; i < modes * at(kColumns); ++i) c[i] = 0.0;
  for (std::size_t i = 0; i < at(1 + ahead_) * modes * at(kReach); ++i) f[i] = 0.0;
  for (std::size_t i = 0; i < modes * at(all); ++i) w[i] = 0.0;
  for (int i = 0; i < u.own; ++i) {
    const std::size_t n = at(i);
    const ModeCoeffs& k = b.mode(u.first + i);
    c[at(kNcq) * modes + n] = -k.c_q, c[at(kNdk) * modes + n] = -k.delta, c[at(kY0) * modes + n] = k.y0;
    c[at(kLossT) * modes + n] = 2.0 * h_ * k.damping;
    c[at(kHalfM) * modes + n] = 0.5 * k.mass, c[at(kHalfK) * modes + n] = 0.5 * k.stiffness;
    // The free speed d samples on, from a unit place and from a unit speed.
    la::Dd q0 = 1.0, v0 = 0.0, q1 = 0.0, v1 = 1.0;
    for (std::size_t d = 0; d < at(1 + ahead_) * kB; ++d) {
      free_step(k, h_, q0, v0);
      free_step(k, h_, q1, v1);
      double* const to = f + (d / kB * modes + n) * at(kReach) + d % kB;
      to[0] = v0.hi, to[kB] = v1.hi;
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

/// Every mode at rest, and nothing left of any push.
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

/// No block before the next one: no pushes to take in, no sums from earlier ones.
void LiveBlocks::restart() noexcept BDSM_NONBLOCKING {
  done_ = 0, block_ = -1;
  m_ = 0;
  last_block_ = offered_block_ = 0;
  last_ = offered_ = last_direct();  // no push yet: this one reaches nothing
  for (double& x : sums_) x = 0.0;
}

/// The passes so far have brought the modes to the start of some block; the pushes since then are kept.
double LiveBlocks::walk() const noexcept BDSM_NONBLOCKING {
  for (const Unit& u : unit_)
    std::copy_n(&column_[u.column + at(kQ * u.modes)], 2 * at(u.modes), walked(u));  // places, then speeds
  double lost = 0.0;
  for (std::int64_t t = done_ > ahead_ ? done_ - 1 - ahead_ : 0; t <= block_; ++t) {
    const int samples = t < block_ ? live_blocks_detail::kB : m_;
    if (samples > 0) lost = 0.0;
    for (int b = 0; samples > 0 && b < bands(); ++b) prepare(b, slot(t));
    for (const Unit& u : unit_) {
      if (samples == 0) break;
      alignas(64) double phi[kUnit * live_blocks_detail::kB];
      drive(u, phi);
      const auto column = [&](int k, int n) noexcept BDSM_NONBLOCKING {
        return column_[u.column + at(k * u.modes + n)];
      };
      for (int n = 0; n < u.modes; ++n) {
        double &q = walked(u)[n], &v = walked(u)[u.modes + n], last = 0.0;
        // ModalBank's step, in the order of advance().
        for (int m = 0; m < samples; ++m) {
          const double dv = fmadd(column(kNcq, n), fmadd(h_, v, q), column(kNdk, n) * v);
          const double v1 = v + fmadd(column(kY0, n), phi[n * live_blocks_detail::kB + m], dv);
          const double mean = 0.5 * (v + v1);
          q = fmadd(h_, v + v1, q);
          v = v1;
          last = column(kLossT, n) * mean * mean;
        }
        lost += last;
      }
    }
  }
  return lost;
}

/// The walk's end into the state.
void LiveBlocks::settle() noexcept BDSM_NONBLOCKING {
  (void)walk();
  for (const Unit& u : unit_) std::copy_n(walked(u), 2 * at(u.modes), &column_[u.column + at(kQ * u.modes)]);
  restart();
}

/// Added up unit by unit, mode by mode.
ModesNow LiveBlocks::now() const noexcept BDSM_NONBLOCKING {
  ModesNow y;
  y.lost = walk();
  for (const Unit& u : unit_)
    for (int n = 0; n < u.modes; ++n) {
      const double q = walked(u)[n], v = walked(u)[u.modes + n];
      y.energy += column_[u.column + at(kHalfM * u.modes + n)] * v * v +
                  column_[u.column + at(kHalfK * u.modes + n)] * q * q;
    }
  return y;
}

/// Found by going through the units: for a state that is read or set, not for a block.
const double* LiveBlocks::column_of(int n, int column) const noexcept BDSM_NONBLOCKING {
  std::size_t p = 0;
  while (n >= unit_[p].first + unit_[p].own) ++p;
  const Unit& u = unit_[p];
  return &column_[u.column + at(column * u.modes + n - u.first)];
}

/// Into the two columns of the state.
void LiveBlocks::put(int n, double q, double v) noexcept BDSM_NONBLOCKING {
  column_[static_cast<std::size_t>(column_of(n, kQ) - column_.data())] = q;
  column_[static_cast<std::size_t>(column_of(n, kV) - column_.data())] = v;
}

/// As in a pass, with the present speed in the place of the four free ones.
void LiveBlocks::speeds_from_modes() noexcept BDSM_NONBLOCKING {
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

/// e = P^T f, panel by panel, each over the rows that its patterns move.
void LiveBlocks::prepare(int b, std::size_t from) const noexcept BDSM_NONBLOCKING {
  const BandAt& x = band_[at(b)];
  const double* const f = &by_row_[from * filled() * kB];
  double* const e = &pattern_push_[x.push];
  for (std::size_t i = 0; i < at(x.patterns) * kB; ++i) e[i] = 0.0;
  const RowPanel* y = &row_panel_[x.panel];
  each_panel(x.patterns, [&](int p, int w) noexcept BDSM_NONBLOCKING {
    // (A panel whose patterns move no row has no weights: its place may be the array's end.)
    gather(w, row_weight_.data() + y->weight, f + y->row * live_blocks_detail::kB, y->rows,
           e + p * live_blocks_detail::kB);
    ++y;
  });
}

/// The units' shares x together, then u_b = P x.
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
    scatter(w, row_weight_.data() + y->weight, sum + p * live_blocks_detail::kB, y->rows,
            to + y->row * live_blocks_detail::kB);
    ++y;
  });
  for (std::size_t i = 0; i < at(listening_) * kB; ++i) to[filled() * kB + i] = sum[at(x.patterns) * kB + i];
}

/// The bands' speeds added up in their order, and laid out by samples.
void LiveBlocks::join() noexcept BDSM_NONBLOCKING {
  double* const f = &free_[slot(done_) * kB * heard_];
  for (std::size_t i = 0; i < heard_; ++i) {
    Vec y[kJ];
    for (Vec& z : y) z = Vec::zero();
    for (const BandAt& x : band_)
      for (int j = 0; j < kJ; ++j) y[j] = simd::add(y[j], Vec::load(&band_sum_[x.sum + i * kB + at(j * kW)]));
    double by_sample[kB];
    for (int j = 0; j < kJ; ++j) simd::store(by_sample + j * kW, y[j]);
    for (std::size_t m = 0; m < kB; ++m) f[m * heard_ + i] = by_sample[m];
  }
  ++done_;
}

/// The units' books added up in their order, with the work that the pushes were booked with.
void LiveBlocks::close_books() noexcept BDSM_NONBLOCKING {
  audit_ = {};
  if (done_ <= ahead_ + 1) return;
  for (const Books& b : books_)
    audit_.before += b.before, audit_.after += b.after, audit_.dissipated += b.lost;
  const double* const w = work_[slot(done_ - 2 - ahead_)];
  audit_.port_work = w[0], audit_.gross_work = w[1];
}

}  // namespace bdsm
