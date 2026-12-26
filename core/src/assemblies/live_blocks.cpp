// -- Assemblies / LiveBlocks: the tables, and what is done once in a block
// ----------------------------------- OBJECT:    how LiveBlocks lays a board out in units and panels, the
// tables M_d of what a push does d
//            samples later, the free speeds in closed form; and the ends of a pass: the units' shares added
//            up at the points, the books, the modes brought up to date.
// INVARIANT: the tables hold what the step of the engine's bank gives, stepped here from a unit push and from
//            a unit place and speed, so there is no second formula for a mode; every sum has one fixed order.
// ENFORCED:  test: test_live_blocks.cpp (against the bank, in which none of these tables exist).
// SEE:       live_blocks.hpp (the overview, the names); live_board.hpp (bands, nodes, points); ADR-0012 A.2.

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
    const auto nodes = static_cast<std::size_t>(x.nodes), modes = static_cast<std::size_t>(x.modes);
    const std::size_t n = nodes * nodes + static_cast<std::size_t>(b.points()) * nodes + 2 * modes;
    most = n > most ? n : most;
  }
  return most;
}

void make_lags(const LiveBoard& b, int lags, int heard, double* scratch, double* lag) noexcept {
  const int points = b.points(), strips = heard / kStrip;
  const auto cell = [=](int d, int i, int j) noexcept -> double& {
    return lag[(static_cast<std::ptrdiff_t>(d * strips + i / kStrip) * points + j) * kStrip + i % kStrip];
  };
  for (std::ptrdiff_t i = 0; i < static_cast<std::ptrdiff_t>(lags) * heard * points; ++i) lag[i] = 0.0;
  const double h = 0.5 / b.fs();
  for (int a = 0; a < b.bands(); ++a) {
    const LiveBand x = b.band(a);
    const int nodes = x.nodes;
    double* const y = scratch;             // [nodes][nodes]: the nodes' answers to pushes at nodes
    double* const z = y + nodes * nodes;   // [points][nodes]: the nodes' answers to pushes at points
    double* const q = z + points * nodes;  // every mode's place and speed after a unit push
    double* const v = q + x.modes;
    for (int n = 0; n < x.modes; ++n) v[n] = b.mode(x.first + n).y0, q[n] = h * v[n];
    for (int d = 0; d < lags; ++d) {
      if (d > 0)
        for (int n = 0; n < x.modes; ++n) free_step(b.mode(x.first + n), h, q[n], v[n]);
      // 1. Between the nodes: sum over the modes of g v g^T, one half and its mirror image.
      for (int i = 0; i < nodes * nodes; ++i) y[i] = 0.0;
      for (int n = 0; n < x.modes; ++n) {
        const double* const g = &x.weight[static_cast<std::size_t>(n) * static_cast<std::size_t>(nodes)];
        for (int r = 0; r < nodes; ++r) {
          const double w = v[n] * g[r];
          double* const row = y + r * nodes;
          for (int s = 0; s <= r; ++s) row[s] = fmadd(w, g[s], row[s]);
        }
      }
      for (int r = 0; r < nodes; ++r)
        for (int s = 0; s < r; ++s) y[s * nodes + r] = y[r * nodes + s];
      // 2. A push at a point goes to four nodes, and a point reads four.
      for (int j = 0; j < points; ++j) {
        const ReadsFour& from = x.points[static_cast<std::size_t>(j)];
        double* const to = z + j * nodes;
        for (int s = 0; s < nodes; ++s) {
          to[s] = 0.0;
          for (int k = 0; k < 4; ++k) to[s] = fmadd(from.weight[k], y[from.at[k] * nodes + s], to[s]);
        }
        for (int i = 0; i < points; ++i) {
          const ReadsFour& r = x.points[static_cast<std::size_t>(i)];
          double& c = cell(d, i, j);
          for (int k = 0; k < 4; ++k) c = fmadd(r.weight[k], to[r.at[k]], c);
        }
      }
      // 3. The listening rows read the modes themselves.
      for (int l = 0; l < 2 * b.mics(); ++l) {
        double* const to = z;  // the points are done with it
        for (int s = 0; s < nodes; ++s) to[s] = 0.0;
        for (int n = 0; n < x.modes; ++n) {
          const Listening e = listening(b, l / 2, x.first + n);
          const double w = v[n] * (l % 2 == 0 ? e.now : e.before);
          const double* const g = &x.weight[static_cast<std::size_t>(n) * static_cast<std::size_t>(nodes)];
          for (int s = 0; s < nodes; ++s) to[s] = fmadd(w, g[s], to[s]);
        }
        for (int j = 0; j < points; ++j) {
          const ReadsFour& from = x.points[static_cast<std::size_t>(j)];
          double& c = cell(d, points + l, j);
          for (int k = 0; k < 4; ++k) c = fmadd(from.weight[k], to[from.at[k]], c);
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

}  // namespace

LiveBlocks::Sizes LiveBlocks::sizes(const LiveBoard& b) noexcept {
  Sizes z;
  z.listening = padded(2 * b.mics(), kLane);
  z.heard = padded(b.points() + 2 * b.mics(), kStrip);
  for (int i = 0; i < b.bands(); ++i) {
    const LiveBand x = b.band(i);
    const int nodes = padded(x.nodes, kLane);
    z.nodes += at(nodes);
    each_unit(x.modes, [&](int, int own) noexcept {
      const int modes = padded(own, kLane);
      ++z.units;
      z.columns += at(modes) * at(kColumns);
      z.reach += at(modes) * at(kReach);
      z.weights += at(modes) * at(nodes + z.listening);
      z.share += at(nodes + z.listening) * kB;
    });
  }
  return z;
}

std::size_t LiveBlocks::required_bytes(const LiveBoard& b, int ahead) noexcept {
  if (!b.ready() || ahead < 0 || ahead > 1) return 0;
  const Sizes z = sizes(b);
  const std::size_t rows = at(b.points()), heard = at(z.heard), lags = kB * at(1 + ahead);
  std::size_t widest = at(z.listening);
  for (int i = 0; i < b.bands(); ++i) widest = std::max(widest, at(padded(b.band(i).nodes, kLane)));
  return Arena::bytes_for<BandAt>(at(b.bands())) + Arena::bytes_for<Unit>(z.units) +
         Arena::bytes_for<ReadsFour>(at(b.bands()) * rows) + Arena::bytes_for<double>(z.columns) +
         Arena::bytes_for<double>(z.reach) + Arena::bytes_for<double>(z.weights) +
         Arena::bytes_for<double>(z.nodes * kB) + Arena::bytes_for<double>(z.share) +
         Arena::bytes_for<Books>(z.units) + Arena::bytes_for<double>(widest * kB) +
         Arena::bytes_for<double>(rows * kB) + 2 * Arena::bytes_for<double>(2 * rows * kB) +
         2 * Arena::bytes_for<double>(2 * kB * heard) + Arena::bytes_for<double>(lags * heard * rows) +
         2 * Arena::bytes_for<double>(heard) + Arena::bytes_for<double>(rows) +
         Arena::bytes_for<double>(at(b.mics())) + Arena::bytes_for<double>(lag_scratch(b)) + Arena::kAlign;
}

Status LiveBlocks::init(Arena& arena, const LiveBoard& b, int ahead) noexcept {
  ready_ = false;
  if (!b.ready() || ahead < 0 || ahead > 1) return Status::invalid_argument;
  // 1. The memory.
  const Sizes z = sizes(b);
  rows_ = b.points(), modes_ = b.modes(), mics_ = b.mics(), ahead_ = ahead;
  listening_ = z.listening, heard_ = z.heard;
  h_ = 0.5 / b.fs();
  const std::size_t rows = at(rows_), heard = at(heard_), lags = kB * at(1 + ahead);
  std::size_t widest = at(listening_);
  for (int i = 0; i < b.bands(); ++i) widest = std::max(widest, at(padded(b.band(i).nodes, kLane)));
  band_ = arena.alloc<BandAt>(at(b.bands()));
  unit_ = arena.alloc<Unit>(z.units);
  reads_ = arena.alloc<ReadsFour>(at(b.bands()) * rows);
  column_ = arena.alloc<double>(z.columns);
  reach_ = arena.alloc<double>(z.reach);
  weight_ = arena.alloc<double>(z.weights);
  node_push_ = arena.alloc<double>(z.nodes * kB);
  share_ = arena.alloc<double>(z.share);
  books_ = arena.alloc<Books>(z.units);
  together_ = arena.alloc<double>(widest * kB);
  by_point_ = arena.alloc<double>(rows * kB);
  by_row_ = arena.alloc<double>(2 * rows * kB);
  by_sample_ = arena.alloc<double>(2 * rows * kB);
  free_ = arena.alloc<double>(2 * kB * heard);
  sum_ = arena.alloc<double>(2 * kB * heard);
  lag_ = arena.alloc<double>(lags * heard * rows);
  now_ = arena.alloc<double>(heard);
  speed_ = arena.alloc<double>(heard);
  move_ = arena.alloc<double>(rows);
  pressure_ = arena.alloc<double>(at(mics_));
  const std::span<double> scratch = arena.alloc<double>(lag_scratch(b));
  if (arena.failed()) return Status::out_of_memory;
  // 2. The units, one band after the other.
  Unit u;  // where the next one's numbers begin
  std::size_t push = 0;
  int p = 0;
  for (int i = 0; i < b.bands(); ++i) {
    const LiveBand x = b.band(i);
    BandAt& to = band_[at(i)];
    to = {padded(x.nodes, kLane), p, 0, push, at(i) * rows};
    push += at(to.nodes) * kB;
    for (int j = 0; j < rows_; ++j) reads_[to.reads + at(j)] = x.points[at(j)];
    each_unit(x.modes, [&](int first, int own) noexcept {
      u.band = i, u.first = x.first + first, u.own = own, u.modes = padded(own, kLane);
      unit_[at(p++)] = u;
      ++to.units;
      fill(b, x, u);
      u.column += at(u.modes) * at(kColumns);
      u.reach += at(u.modes) * at(kReach);
      u.weight += at(u.modes) * at(to.nodes + listening_);
      u.share += at(to.nodes + listening_) * kB;
    });
  }
  // 3. What a push does later.
  make_lags(b, static_cast<int>(lags), heard_, scratch.data(), lag_.data());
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
  const int nodes = band_[at(u.band)].nodes, all = nodes + listening_;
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
    // The weights: the nodes' panels, then the listening rows', each [modes][its width].
    const double* const g = &x.weight[at(u.first - x.first + i) * at(x.nodes)];
    each_panel(nodes, [&](int r, int width) noexcept {
      for (int s = 0; s < width && r + s < x.nodes; ++s) w[at(r) * modes + n * at(width) + at(s)] = g[r + s];
    });
    each_panel(listening_, [&](int r, int width) noexcept {
      for (int s = 0; s < width && r + s < 2 * mics_; ++s) {
        const Listening e = listening(b, (r + s) / 2, u.first + i);
        w[at(nodes + r) * modes + n * at(width) + at(s)] = (r + s) % 2 == 0 ? e.now : e.before;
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
    const BandAt& x = band_[at(u.band)];
    const double* const v = &column_[u.column + at(kV * u.modes)];
    alignas(64) double nu[kUnit * live_blocks_detail::kB];
    for (int n = 0; n < u.modes; ++n)
      for (int m = 0; m < live_blocks_detail::kB; ++m) nu[n * live_blocks_detail::kB + m] = v[n];
    double* const share = &share_[u.share];
    for (std::size_t i = 0; i < at(x.nodes + listening_) * kB; ++i) share[i] = 0.0;
    gather_all(&weight_[u.weight], nu, x.nodes, u.modes, share);
    gather_all(&weight_[u.weight] + x.nodes * u.modes, nu, listening_, u.modes, share + at(x.nodes) * kB);
  }
  add_up();
  for (std::size_t j = 0; j < at(rows_); ++j) speed_[j] = by_point_[j * kB];
  for (std::size_t l = 0; l < 2 * at(mics_); ++l) speed_[at(rows_) + l] = together_[l * kB];
}

// ===========================================================================================================
// The pass's first and last pieces
// ===========================================================================================================

void LiveBlocks::prepare(int b, std::size_t from) noexcept BDSM_NONBLOCKING {
  const BandAt& x = band_[at(b)];
  double* const e = &node_push_[x.push];
  for (std::size_t i = 0; i < at(x.nodes) * kB; ++i) e[i] = 0.0;
  const double* f = &by_row_[from * at(rows_) * kB];
  for (std::size_t j = 0; j < at(rows_); ++j, f += kB) {
    const ReadsFour& r = reads_[x.reads + j];
    Vec y[kJ];
    for (int i = 0; i < kJ; ++i) y[i] = Vec::load(f + i * kW);
    for (int k = 0; k < 4; ++k) {
      double* const to = e + r.at[k] * kB;
      const Vec w = Vec::broadcast(r.weight[k]);
      for (int i = 0; i < kJ; ++i) simd::store(to + i * kW, simd::fmadd(w, y[i], Vec::load(to + i * kW)));
    }
  }
}

void LiveBlocks::add_up() noexcept BDSM_NONBLOCKING {
  double* const sum = together_.data();
  const auto add_shares = [&](int first, int units, std::size_t skip, std::size_t count) noexcept {
    for (std::size_t i = 0; i < count; ++i) sum[i] = 0.0;
    for (int p = first; p < first + units; ++p) {
      const Unit& u = unit_[at(p)];
      const double* const s = &share_[u.share + (skip == 0 ? 0 : at(band_[at(u.band)].nodes) * kB)];
      for (std::size_t i = 0; i < count; i += at(kW))
        simd::store(sum + i, simd::add(Vec::load(sum + i), Vec::load(s + i)));
    }
  };
  for (double& x : by_point_) x = 0.0;
  for (const BandAt& x : band_) {
    add_shares(x.unit, x.units, 0, at(x.nodes) * kB);
    double* to = by_point_.data();
    for (std::size_t j = 0; j < at(rows_); ++j, to += kB) {
      const ReadsFour& r = reads_[x.reads + j];
      for (int i = 0; i < kJ; ++i) {
        Vec y = Vec::load(to + i * kW);
        for (int k = 0; k < 4; ++k)
          y = simd::fmadd(Vec::broadcast(r.weight[k]), Vec::load(sum + r.at[k] * kB + at(i * kW)), y);
        simd::store(to + i * kW, y);
      }
    }
  }
  add_shares(0, units(), 1, at(listening_) * kB);
}

void LiveBlocks::join() noexcept BDSM_NONBLOCKING {
  add_up();
  double* const f = &free_[slot(next_) * kB * at(heard_)];
  for (std::size_t m = 0; m < kB; ++m) {
    double* const to = f + m * at(heard_);
    for (std::size_t j = 0; j < at(rows_); ++j) to[j] = by_point_[j * kB + m];
    for (std::size_t l = 0; l < 2 * at(mics_); ++l) to[at(rows_) + l] = together_[l * kB + m];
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
