// -- Junctions / LoudString: the tables of a stretched string, the look at its shape, pass and mean ---------
// OBJECT:    the bodies of LoudString.
// INVARIANT: that of loud_string.hpp. Every sum over places is added up in four lanes, which reduce_tree()
//            joins, and every sum over lags in the order of the lags: so the bits do not depend on the width
//            of the vectors.
// ENFORCED:  test: test_loud_string.cpp.
// SEE:       loud_string.hpp (the model: read its overview first); resonators/pair_body.hpp (the numbers);
//            simd/simd.hpp (the vectors).

#include "bdsm/junctions/loud_string.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

#include "bdsm/fp.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

namespace {

constexpr int kB = kLoopBlock;        ///< samples in a block
constexpr int kLanes = 4;             ///< in which every sum over places or lags is added up
constexpr int kPlaces = kBlockLanes;  ///< places in a chunk
using V = simd::vec<double, simd::chunk_width<double, kLanes>()>;
constexpr int kW = V::width;           ///< lanes of a vector,
constexpr int kVectors = kLanes / kW;  ///< and how many of them make the four
/// Such a sum while it is under way.
struct Sum {
  V part[kVectors];  ///< its lanes
};

/// An index, as the containers want it.
constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
/// All lanes 0.
BDSM_ALWAYS_INLINE void begin(Sum& s) noexcept BDSM_NONBLOCKING {
  BDSM_SIMD_UNROLL
  for (V& x : s.part) x = V::zero();
}

/// The exact motion over a sample as its small steps make it: from a place and a speed, with a steady push
/// of 1 in each step, to those at the end.
struct Step {
  double q = 0.0;  ///< the place
  double v = 0.0;  ///< the speed
};
/// Partial n of `from` through a sample; push: the force on it in units of its own [N].
Step through(const BlockSource& from, int n, Step x, double push) noexcept {
  const std::size_t i = at(n);
  for (int j = 0; j < from.steps; ++j) {
    const double v = x.v - (from.c_q[i] * (x.q + from.half * x.v) + from.delta[i] * x.v) + from.y0[i] * push;
    x.q += from.half * (x.v + v);
    x.v = v;
  }
  return x;
}
/// Half the angle by which partial n turns in a small step, as the step makes it.
double half_turn(const BlockSource& from, int n) noexcept {
  const std::size_t i = at(n);
  return std::atan(from.half * std::sqrt(from.c_q[i] / from.y0[i] / from.mass[i]));
}
/// How many of `count` partials, the first, lie below `top_hz`.
int below(const BlockSource& from, int count, double top_hz) noexcept {
  const double hz = from.steps / (std::numbers::pi * from.sample);  // per half a turn
  int n = 0;
  while (n < count && half_turn(from, n) * hz < top_hz) ++n;
  return n;
}
/// tan x / x: by how much a partial that turns by 2 x in a step goes too fast for its place.
double too_fast(double x) noexcept { return x > 0.0 ? std::tan(x) / x : 1.0; }

/// raw[k] = sum_n u[n] u[n + first + k] for Lags lags, n over `places` places in fours.
template <int Lags>
void products(const double* u, int places, int first, double* raw) noexcept BDSM_NONBLOCKING {
  Sum sum[Lags];
  BDSM_SIMD_UNROLL
  for (Sum& s : sum) begin(s);
  for (int n = 0; n < places; n += kLanes) {
    BDSM_SIMD_UNROLL
    for (int r = 0; r < kVectors; ++r) {
      const V here = V::load(u + n + r * kW);
      BDSM_SIMD_UNROLL
      for (int k = 0; k < Lags; ++k)
        sum[k].part[r] = simd::fmadd(here, V::load(u + n + first + k + r * kW), sum[k].part[r]);
    }
  }
  BDSM_SIMD_UNROLL
  for (int k = 0; k < Lags; ++k) raw[k] = simd::reduce_tree(sum[k].part);
}

/// The brackets of the overview's force on q_n for a chunk of places from n on: sum_k S_|k| u[n + k] over
/// all lags |k| < 4 J. Each vector of u is loaded once and serves every place that it is near to.
template <int J>
BDSM_ALWAYS_INLINE void brackets(const double* u, const V (&S)[kLanes * J],
                                 V (&out)[kPlaces / kW]) noexcept BDSM_NONBLOCKING {
  constexpr int kLast = kLanes * J - 1;
  BDSM_SIMD_UNROLL
  for (V& x : out) x = V::zero();
  BDSM_SIMD_UNROLL
  for (int o = -kLast; o <= kPlaces - kW + kLast; ++o) {
    const V near = V::load(u + o);
    BDSM_SIMD_UNROLL
    for (int j = 0; j < kPlaces / kW; ++j)
      if (const int k = o < j * kW ? j * kW - o : o - j * kW; k <= kLast)
        out[j] = simd::fmadd(near, S[k], out[j]);
  }
}

/// y(m + l) += sum_j a_j(l) x_j for l = 0 .. 31 - m, the three directions of a pull together. Eight at a
/// time: the eight that m lies in begin before it, and there the rows a_j have their zeros.
void add_answers(double* BDSM_RESTRICT y, const std::array<const double*, kLoopAxes>& a,
                 const std::array<double, kLoopAxes>& x, int m) noexcept BDSM_NONBLOCKING {
  constexpr int kLead = LoudString::kLead;
  using W = simd::vec<double, simd::chunk_width<double, kLead>()>;
  static_assert(kB % kLead == 0);
  const W by[kLoopAxes] = {W::broadcast(x[0]), W::broadcast(x[1]), W::broadcast(x[2])};
  for (int from = m / kLead * kLead; from < kB; from += kLead) {
    BDSM_SIMD_UNROLL
    for (int v = 0; v < kLead; v += W::width) {
      W sum = W::load(y + from + v);
      BDSM_SIMD_UNROLL
      for (int j = 0; j < kLoopAxes; ++j) sum = simd::fmadd(W::load(a[at(j)] + (from - m) + v), by[j], sum);
      simd::store(y + from + v, sum);
    }
  }
}

/// Two places m and k - m that make the lag k together, taken by the smaller one, m: how much of the pair
/// counts at k = 2 m + (0, 1, 2, 3) for even m, and at 2 m + (-2, -1, 0, 1) for odd m. A place that makes a
/// lag with itself counts half.
alignas(kCacheLine) constexpr double kFrom[2][kLanes] = {{0.5, 1.0, 1.0, 1.0}, {0.0, 0.0, 0.5, 1.0}};

/// The way from 0 to 1 within a block, at each edge between two samples: x^2 (3 - 2 x), x = m / 32.
constexpr std::array<double, at(kB + 1)> kRamp = [] {
  std::array<double, at(kB + 1)> way{};
  for (int m = 0; m <= kB; ++m) {
    const double x = static_cast<double>(m) / kB;
    way[at(m)] = x * x * (3.0 - 2.0 * x);
  }
  return way;
}();

/// What the board answers if nobody has said it: nothing.
alignas(kCacheLine) constexpr std::array<double, LoudString::kLead + kB> kNoAnswer{};

}  // namespace

// ===========================================================================================================
// Room for a pass
// ===========================================================================================================

/// What goes from sample to sample in a pass and is over with it. Lag k of a partial along stands at [k].
struct LoudString::Room {
  static constexpr int kMargin = kMostLags;  ///< slopes before the first and behind the last
  /// The whole motion across, laid out like own_.
  alignas(kCacheLine) std::array<double, at(kMostPlaces / kBlockLanes * kChunk)> motion;
  /// The slopes up and down: that of the end, twice as large, at [kMargin]. Before it the same mirrored.
  alignas(kCacheLine) std::array<double, at(kMargin + kMostPlaces + kMargin)> up;
  alignas(kCacheLine) std::array<double, at(kMostPlaces)> across;  ///< and those across
  /// The kicks: a change of speed for each place, per direction [m/s].
  alignas(kCacheLine) std::array<std::array<double, at(kMostPlaces)>, kD> kick;
  alignas(kCacheLine) std::array<double, at(kMostLags)> w;  ///< the whole motion along: places [m],
  std::array<double, at(kMostLags)> v;                      ///< and speeds [m/s]
  std::array<double, at(kMostLags)> p;                      ///< the overview's p_k; [0] is 0
  std::array<double, at(kMostLags)> kick_along;             ///< the kicks there [m/s]

  /// The slope up and down at place 0; the places before it are the lags' mirror.
  [[nodiscard]] double* slopes() noexcept BDSM_NONBLOCKING { return up.data() + kMargin; }
  [[nodiscard]] const double* slopes() const noexcept BDSM_NONBLOCKING { return up.data() + kMargin; }
};

// ===========================================================================================================
// Plan time
// ===========================================================================================================

namespace {
/// Places in the table of a string with so many partials: its end and they, in chunks, as many as fit.
int places_for(int partials) noexcept {
  return std::min((partials + kPlaces) / kPlaces * kPlaces, LoudString::kMostPlaces);
}
/// Lags for so many partials along: none has none, else lag 0 and they, in fours, as many as fit.
int lags_for(int along) noexcept {
  return along == 0 ? 0 : std::min((along + kLanes) / kLanes * kLanes, LoudString::kMostLags);
}
/// n partials, and as many more, but not above `most`, as there is room for in registers that `by` places
/// fill. The first place is not a partial's: it is the end's, or lag 0.
int filled(int n, int by, int most) noexcept { return std::min((n + by) / by * by - 1, most); }
}  // namespace

/// Declared in the header.
std::size_t LoudString::required_bytes(int partials, int along) noexcept {
  if (partials < 1 || along < 0) return 0;
  const std::size_t chunks = at(places_for(partials) / kPlaces), lags = at(lags_for(along));
  return Arena::bytes_for<double>(chunks * at(kColumns * kPlaces)) +
         Arena::bytes_for<double>(chunks * at(kChunk)) + Arena::bytes_for<double>(at(kAlongColumns) * lags) +
         Arena::bytes_for<double>(2 * lags) + Arena::bytes_for<Turn>(chunks * at(kPlaces));
}

/// Declared in the header.
Status LoudString::init(Arena& arena, int partials, int along) noexcept {
  room_ = places_ = lags_ = partials_ = along_ = groups_ = all_ = all_along_ = 0;
  if (required_bytes(partials, along) == 0) return Status::invalid_argument;
  const int places = places_for(partials), lags = lags_for(along);
  table_ = arena.alloc<double>(at(places * kColumns));
  own_ = arena.alloc<double>(at(places / kPlaces * kChunk));
  along_table_ = arena.alloc<double>(at(kAlongColumns * lags));
  own_along_ = arena.alloc<double>(at(2 * lags));
  turn_ = arena.alloc<Turn>(at(places));
  if (arena.failed()) return Status::out_of_memory;
  room_ = places, lags_ = lags;
  all_ = partials, all_along_ = along;
  return Status::ok;
}

/// Declared in the header.
Status LoudString::build(const Source& source) noexcept {
  partials_ = along_ = groups_ = places_ = 0;
  const PairBody *const across = source.across, *const along = source.along;
  const auto above_zero = [](double x) noexcept { return x > 0.0 && std::isfinite(x); };
  if (room_ == 0 || across == nullptr || !across->built() || across->partials() != all_ ||
      (along != nullptr ? along->partials() : 0) != all_along_ ||
      (!source.strike.empty() && source.strike.size() != at(all_)) || !above_zero(source.stretch_n) ||
      !above_zero(source.length_m))
    return Status::invalid_argument;
  if (along != nullptr &&
      (!along->built() || along->source().steps != 1 || along->source().sample != across->source().sample))
    return Status::invalid_argument;
  stretch_n_ = source.stretch_n, length_m_ = source.length_m;
  sample_ = across->source().sample, rate_ = 1.0 / sample_;
  const double T = sample_, L = length_m_, pi = std::numbers::pi;

  // 1. Across. Place 0 is the end: its place goes along with its speed, and a move of it in a sample counts
  //    half in that sample. No kick reaches it, for it is the bridge's.
  std::fill(table_.begin(), table_.end(), 0.0);
  cell(kA0, 0) = 1.0, cell(kA1, 0) = T, cell(kA3, 0) = 1.0;
  cell(kGq, 0) = 0.5 * T, cell(kGv, 0) = 1.0;
  cell(kSlope, 0) = 2.0 / L;
  const BlockSource& bank = across->source();
  const int most = below(bank, std::min(all_, room_ - 1), kReach / T);
  const int partials = filled(below(bank, most, kTopHz), kPlaces, most);
  for (int n = 0; n < partials; ++n) {
    const int i = n + 1;
    const Step place = through(bank, n, {1.0, 0.0}, 0.0), speed = through(bank, n, {0.0, 1.0}, 0.0);
    cell(kA0, i) = place.q, cell(kA1, i) = speed.q, cell(kA2, i) = place.v, cell(kA3, i) = speed.v;
    // The end's change of speed goes half before the sample's motion and half after it (cb_string.hpp).
    const double share = across->share(n);
    cell(kGq, i) = -0.5 * share * speed.q, cell(kGv, i) = -0.5 * share * (speed.v + 1.0);
    const double weight = source.strike.empty() ? 0.0 : source.strike[at(n)];
    const Step struck = through(bank, n, {}, weight);
    cell(kHq, i) = struck.q, cell(kHv, i) = struck.v, cell(kStrike, i) = weight;
    const double slope = std::sqrt(too_fast(half_turn(bank, n))) * i * pi / L;
    cell(kSlope, i) = slope;
    cell(kKick, i) = -T * slope * 0.25 * L / bank.mass[at(n)];
    cell(kEnd, i) = bank.end[at(n)];
    turn_[at(n)] = {.slope = slope * slope,
                    .still = bank.mass[at(n)] / across->stiffness(n),
                    .ahead = 0.125 * kB * T * L * slope * slope / bank.mass[at(n)],
                    .share = share};
  }

  // 2. Along itself, partial k at lag k. A push that comes in kicks holds a partial that turns fast a little
  //    less than a steady one, by the same tan x / x: so here the factor stands in the slope twice.
  std::fill(along_table_.begin(), along_table_.end(), 0.0);
  int lags = 0;
  if (along != nullptr) {
    const BlockSource& rod = along->source();
    const int most_along = below(rod, std::min(all_along_, lags_ - 1), kReach / T);
    lags = below(rod, most_along, kAlongTopHz);
    if (lags > 0) lags = filled(lags, kGroup, most_along);
    // A bank cannot be empty: a string without a partial below the limit has one that hangs on nothing.
    if (lags > 0 && !(rod.end[0] != 0.0)) lags = 0;
    for (int k = 1; k <= lags; ++k) {
      const auto put = [&](int column, double x) { along_table_[at(column * lags_ + k)] = x; };
      const Step place = through(rod, k - 1, {1.0, 0.0}, 0.0), speed = through(rod, k - 1, {0.0, 1.0}, 0.0);
      put(kB0, place.q), put(kB1, speed.q), put(kB2, place.v), put(kB3, speed.v);
      const double share = along->share(k - 1);
      put(kBGq, -0.5 * share * speed.q), put(kBGv, -0.5 * share * (speed.v + 1.0));
      const double slope = too_fast(half_turn(rod, k - 1)) * k * pi / L;
      put(kBSlope, slope);
      put(kBKick, -T * slope * 0.5 * L * stretch_n_ / rod.mass[at(k - 1)]);
      put(kBEnd, rod.end[at(k - 1)]);
      put(kThere, 1.0);
    }
  }
  std::fill(own_.begin(), own_.end(), 0.0);
  std::fill(own_along_.begin(), own_along_.end(), 0.0);
  level_ = kept_ = 0.0;
  waiting_ = false;
  partials_ = partials, along_ = lags;
  places_ = places_for(partials);
  groups_ = lags == 0 ? 0 : (lags + kGroup) / kGroup;
  return Status::ok;
}

// ===========================================================================================================
// The shape at a moment
// ===========================================================================================================

/// Declared in the header.
void LoudString::enter(const Motion& from, Room& x) const noexcept BDSM_NONBLOCKING {
  const double* const slope = table_.data() + kSlope * kPlaces;
  const auto put = [&](int i, int t, double q, double v) noexcept BDSM_NONBLOCKING {
    const int chunk = i / kPlaces, lane = i % kPlaces;
    double* const to = x.motion.data() + chunk * kChunk + 2 * t * kPlaces;
    to[lane] = q, to[kPlaces + lane] = v;
    (t == 0 ? x.slopes() : x.across.data())[i] = slope[chunk * kColumns * kPlaces + lane] * q;
  };
  for (int t = 0; t < kD; ++t) {
    put(0, t, from.place[at(t)], from.speed[at(t)]);
    for (int n = 0; n < partials_; ++n)
      put(n + 1, t, from.state[pair_place(n) + t], from.state[pair_speed(n) + t]);
    for (int i = partials_ + 1; i < places_; ++i) put(i, t, 0.0, 0.0);
  }
  // Behind the last place there is nothing, as far as a lag reaches.
  std::fill_n(x.slopes() + places_, Room::kMargin, 0.0);
  for (int k = 0; k < kGroup * groups_; ++k) {
    const bool there = k > 0 && k <= along_;
    x.w[at(k)] = there ? from.along[pair_place(k - 1)] : 0.0;
    x.v[at(k)] = there ? from.along[pair_speed(k - 1)] : 0.0;
  }
}

/// Declared in the header.
LoudString::Sums LoudString::squares(const Room& x) const noexcept BDSM_NONBLOCKING {
  Sums sums;
  for (int t = 0; t < kD; ++t) {
    const double* const slopes = t == 0 ? x.slopes() : x.across.data();
    products<1>(slopes, places_, 0, &sums.squares[at(t)]);
  }
  return sums;
}

/// Declared in the header.
double LoudString::even_kicks(const double* slopes, double pull,
                              double* kick) const noexcept BDSM_NONBLOCKING {
  const V by = V::broadcast(pull);
  Sum push;
  begin(push);
  const double* table = table_.data();
  for (int n = 0; n < places_; n += kPlaces, table += kColumns * kPlaces) {
    BDSM_SIMD_UNROLL
    for (int l = 0; l < kPlaces; l += kW) {
      const V f = simd::mul(simd::mul(V::load(slopes + n + l), by), V::load(table + kKick * kPlaces + l));
      simd::store(kick + n + l, f);
      V& sum = push.part[l % kLanes / kW];
      sum = simd::fmadd(f, V::load(table + kEnd * kPlaces + l), sum);
    }
  }
  return 0.5 * simd::reduce_tree(push.part);
}

/// Declared in the header; the overview's "The energy". In the code's slopes, a_0 twice as large, the first
/// line of p_0 is a quarter of all squares less an eighth of the end's, and the bracket of the force on the
/// end is four times what the bridge is pulled with.
template <int J>
LoudString::Looked LoudString::look(Room& x, const Sums& sums, const EndAlong& end,
                                    double part) const noexcept BDSM_NONBLOCKING {
  double* const u = x.slopes();
  const double* const h = x.across.data();
  const double C = stretch_n_ * part;
  Looked l;
  // With p_0 and the kicks along it is known what the string has pulled along itself in the sample that ends
  // here: half of what the end's pull is now, and half of the next kicks' momentum. So the end's move is
  // known, too, and with it its place and twice S_0.
  const auto end_pulled = [&]() noexcept BDSM_NONBLOCKING {
    l.end[2] = C * l.even;
    l.move = fmadd(end.answer, fmadd(rate_, l.push[2], 0.5 * l.end[2]), end.move);
    return 2.0 * C * (l.even + fmadd(0.5 * sample_, l.move, end.place) / length_m_);
  };
  if constexpr (J == 0) {
    // An even pull: the same factor for every slope.
    l.even = 0.25 * (sums.squares[0] + sums.squares[1]) - 0.125 * (u[0] * u[0] + h[0] * h[0]);
    const double pull = end_pulled();
    l.push[0] = even_kicks(u, pull, x.kick[0].data());
    l.push[1] = even_kicks(h, pull, x.kick[1].data());
    l.end[0] = 0.25 * pull * u[0];
    l.end[1] = 0.25 * pull * h[0];
    return l;
  } else {
    constexpr int kLags = kGroup * J;
    // 1. The slopes go on evenly before the first.
    for (int n = 1; n < kLags; ++n) u[-n] = u[n];

    // 2. The products over all places at each lag, two groups at a time.
    alignas(kCacheLine) double raw[kLags];
    BDSM_SIMD_UNROLL
    for (int j = 0; j + 2 <= J; j += 2) products<2 * kGroup>(u, places_, kGroup * j, raw + kGroup * j);
    if constexpr (J % 2 == 1) products<kGroup>(u, places_, kLags - kGroup, raw + kLags - kGroup);

    // 3. The sums of two places that make a lag together, 0 < m < k. Each pair is taken once, by its smaller
    //    place, and one that is a place with itself half. For place m the lags from 2 m on count.
    V sum[J][kVectors];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) BDSM_SIMD_UNROLL
    for (int r = 0; r < kVectors; ++r) sum[j][r] = V::load(raw + kGroup * j + r * kW);
    BDSM_SIMD_UNROLL
    for (int m = 1; m < 2 * J; ++m) {
      const V here = V::broadcast(u[m]);
      BDSM_SIMD_UNROLL
      for (int r = 0; r < kVectors; ++r) {
        const V share = simd::mul(here, V::load(kFrom[m % 2] + r * kW));
        sum[m / 2][r] = simd::fmadd(share, V::load(u + kGroup * (m / 2) - m + r * kW), sum[m / 2][r]);
        BDSM_SIMD_UNROLL
        for (int j = m / 2 + 1; j < J; ++j)
          sum[j][r] = simd::fmadd(here, V::load(u + kGroup * j - m + r * kW), sum[j][r]);
      }
    }
    l.even = 0.25 * (raw[0] + sums.squares[1]) - 0.125 * (u[0] * u[0] + h[0] * h[0]);

    // 4. p_k where there is a partial along, and the kick that it gets; with these the end's move.
    Sum push;
    begin(push);
    const auto along = [this](int column, int k) noexcept BDSM_NONBLOCKING {
      return V::load(along_table_.data() + column * lags_ + k);
    };
    const V half = V::broadcast(0.5), by = V::broadcast(C), some = V::broadcast(part);
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) BDSM_SIMD_UNROLL
    for (int r = 0; r < kVectors; ++r) {
      const int k = kGroup * j + r * kW;
      const V p = simd::mul(simd::mul(sum[j][r], half), along(kThere, k));
      const V f = simd::mul(simd::mul(p, some), along(kBKick, k));
      simd::store(x.p.data() + k, p);
      simd::store(x.kick_along.data() + k, f);
      push.part[r] = simd::fmadd(f, along(kBEnd, k), push.part[r]);
    }
    l.push[2] = 0.5 * simd::reduce_tree(push.part);
    const double pull = end_pulled();

    // 5. The partials along with that move in them, and how much the pull rises, S_k.
    alignas(kCacheLine) double S[kLags];
    Sum at_end;  // of S_k a_k, which pull the end up and down
    begin(at_end);
    const V moved = V::broadcast(l.move);
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) BDSM_SIMD_UNROLL
    for (int r = 0; r < kVectors; ++r) {
      const int k = kGroup * j + r * kW;
      const V w = simd::fmadd(along(kBGq, k), moved, V::load(x.w.data() + k));
      const V s = simd::mul(simd::fmadd(along(kBSlope, k), w, V::load(x.p.data() + k)), by);
      simd::store(x.w.data() + k, w);
      simd::store(x.v.data() + k, simd::fmadd(along(kBGv, k), moved, V::load(x.v.data() + k)));
      simd::store(S + k, s);
      at_end.part[r] = simd::fmadd(s, V::load(u + k), at_end.part[r]);
    }
    S[0] = pull;
    l.end[0] = 0.25 * fmadd(pull, u[0], 2.0 * simd::reduce_tree(at_end.part));
    l.end[1] = 0.25 * pull * h[0];

    // 6. The kicks across. S_0 stands for both sides of lag 0, so it is there twice as large already.
    V rises[kLags];
    BDSM_SIMD_UNROLL
    for (int k = 0; k < kLags; ++k) rises[k] = V::broadcast(S[k]);
    Sum up;
    begin(up);
    const double* table = table_.data();
    for (int n = 0; n < places_; n += kPlaces, table += kColumns * kPlaces) {
      V bracket[kPlaces / kW];
      brackets<J>(u + n, rises, bracket);
      BDSM_SIMD_UNROLL
      for (int i = 0; i < kPlaces / kW; ++i) {
        const V f = simd::mul(bracket[i], V::load(table + kKick * kPlaces + i * kW));
        simd::store(x.kick[0].data() + n + i * kW, f);
        V& all = up.part[i % kVectors];
        all = simd::fmadd(f, V::load(table + kEnd * kPlaces + i * kW), all);
      }
    }
    l.push[0] = 0.5 * simd::reduce_tree(up.part);
    l.push[1] = even_kicks(h, pull, x.kick[1].data());
    return l;
  }
}

/// Declared in the header.
LoudString::Looked LoudString::look_at(Room& x, double end_along) const noexcept BDSM_NONBLOCKING {
  const Sums sums = squares(x);
  const EndAlong end{end_along, 0.0, 0.0};
  static_assert(kMostGroups == 6);
  switch (groups_) {
    case 0:
      return look<0>(x, sums, end, 1.0);
    case 1:
      return look<1>(x, sums, end, 1.0);
    case 2:
      return look<2>(x, sums, end, 1.0);
    case 3:
      return look<3>(x, sums, end, 1.0);
    case 4:
      return look<4>(x, sums, end, 1.0);
    case 5:
      return look<5>(x, sums, end, 1.0);
    default:
      return look<6>(x, sums, end, 1.0);
  }
}

/// Declared in the header.
double LoudString::loudness(const Room& x, const Looked& at_it) const noexcept BDSM_NONBLOCKING {
  double squares = at_it.even * at_it.even;
  for (int k = 1; k <= along_; ++k) squares = fmadd(0.5 * x.p[at(k)], x.p[at(k)], squares);
  return stretch_n_ * stretch_n_ * squares;
}

/// Declared in the header.
double LoudString::level(const Motion& motion) const noexcept BDSM_NONBLOCKING {
  Room x;
  enter(motion, x);
  return loudness(x, look_at(x, motion.along_place));
}

/// Declared in the header.
double LoudString::energy(const Motion& motion) const noexcept BDSM_NONBLOCKING {
  Room x;
  enter(motion, x);
  const Looked l = look_at(x, motion.along_place);
  double all = l.even * (0.5 * l.even + motion.along_place / length_m_);
  for (int k = 1; k <= along_; ++k) {
    const double b = along_table_[at(kBSlope * lags_ + k)] * x.w[at(k)], p = x.p[at(k)];
    all = fmadd(0.5 * p, fmadd(0.5, p, b), all);
  }
  return stretch_n_ * length_m_ * all;
}

// ===========================================================================================================
// A pass
// ===========================================================================================================

/// Declared in the header. The two motions side by side: the kicks' own is what the bridge is pulled with,
/// the whole one says where the string is.
template <bool Struck, bool Even>
LoudString::Sums LoudString::sample(Room& x, double* own, const std::array<double, kLoopAxes>& owed,
                                    const std::array<double, kD>& push) const noexcept BDSM_NONBLOCKING {
  Sum free[kD], squares[kD];
  V moved[kD], pushed[kD];
  BDSM_SIMD_UNROLL
  for (int t = 0; t < kD; ++t) {
    begin(free[t]), begin(squares[t]);
    moved[t] = V::broadcast(owed[at(t)]), pushed[t] = V::broadcast(push[at(t)]);
  }
  const double* table = table_.data();
  double* motion = x.motion.data();
  double* const slopes[kD] = {x.slopes(), x.across.data()};
  for (int n = 0; n < places_; n += kPlaces, table += kColumns * kPlaces, motion += kChunk, own += kChunk) {
    BDSM_SIMD_UNROLL
    for (int i = 0; i < kPlaces; i += kW) {
      const auto column = [table, i](int c) noexcept BDSM_NONBLOCKING {
        return V::load(table + c * kPlaces + i);
      };
      const V a0 = column(kA0), a1 = column(kA1), a2 = column(kA2), a3 = column(kA3);
      const V gq = column(kGq), gv = column(kGv), slope = column(kSlope), end = column(kEnd);
      const int r = i % kLanes / kW;
      BDSM_SIMD_UNROLL
      for (int t = 0; t < kD; ++t) {
        const V kick = V::load(x.kick[at(t)].data() + n + i);
        // What the kicks alone have made.
        double *const place = own + 2 * t * kPlaces + i, *const speed = place + kPlaces;
        V q = V::load(place), v = simd::add(V::load(speed), kick);
        const V after = simd::fmadd(a3, v, simd::mul(a2, q));
        simd::store(place, simd::fmadd(a1, v, simd::mul(a0, q)));
        simd::store(speed, after);
        free[t].part[r] = simd::fmadd(end, after, free[t].part[r]);
        // The whole motion. The end's move across in the sample before counts only now.
        double *const at_place = motion + 2 * t * kPlaces + i, *const at_speed = at_place + kPlaces;
        q = simd::fmadd(gq, moved[t], V::load(at_place));
        v = simd::fmadd(gv, moved[t], simd::add(V::load(at_speed), kick));
        V now = simd::fmadd(a1, v, simd::mul(a0, q)), then = simd::fmadd(a3, v, simd::mul(a2, q));
        if constexpr (Struck) {
          now = simd::fmadd(column(kHq), pushed[t], now);
          then = simd::fmadd(column(kHv), pushed[t], then);
        }
        simd::store(at_place, now);
        simd::store(at_speed, then);
        const V a = simd::mul(slope, now);
        simd::store(slopes[t] + n + i, a);
        if (Even || t == 1) squares[t].part[r] = simd::fmadd(a, a, squares[t].part[r]);
      }
    }
  }
  Sums sums;
  for (int t = 0; t < kD; ++t) {
    sums.free[at(t)] = simd::reduce_tree(free[t].part);
    sums.squares[at(t)] = simd::reduce_tree(squares[t].part);
  }
  return sums;
}

/// Declared in the header.
template <int J>
double LoudString::sample_along(Room& x, double* own, double owed) const noexcept BDSM_NONBLOCKING {
  Sum free;
  begin(free);
  const V moved = V::broadcast(owed);
  const auto column = [this](int c, int k) noexcept BDSM_NONBLOCKING {
    return V::load(along_table_.data() + c * lags_ + k);
  };
  BDSM_SIMD_UNROLL
  for (int k = 0; k < kGroup * J; k += kW) {
    const V a0 = column(kB0, k), a1 = column(kB1, k), a2 = column(kB2, k), a3 = column(kB3, k);
    const V kick = V::load(x.kick_along.data() + k);
    V q = V::load(own + k), v = simd::add(V::load(own + lags_ + k), kick);
    const V after = simd::fmadd(a3, v, simd::mul(a2, q));
    simd::store(own + k, simd::fmadd(a1, v, simd::mul(a0, q)));
    simd::store(own + lags_ + k, after);
    V& sum = free.part[k % kLanes / kW];
    sum = simd::fmadd(column(kBEnd, k), after, sum);
    q = simd::fmadd(column(kBGq, k), moved, V::load(x.w.data() + k));
    v = simd::fmadd(column(kBGv, k), moved, simd::add(V::load(x.v.data() + k), kick));
    simd::store(x.w.data() + k, simd::fmadd(a1, v, simd::mul(a0, q)));
    simd::store(x.v.data() + k, simd::fmadd(a3, v, simd::mul(a2, q)));
  }
  return simd::reduce_tree(free.part);
}

/// Declared in the header; the overview's "A block".
template <int J, bool Struck>
void LoudString::go(const Motion& from, const Block& b) noexcept BDSM_NONBLOCKING {
  Room x;
  enter(from, x);
  EndAlong end{from.along_place, 0.0, 0.0};
  double speed_along = from.along_speed;
  double *const own = own_.data(), *const own_along = own_along_.data();
  std::fill(own_.begin(), own_.end(), 0.0);
  std::fill(own_along_.begin(), own_along_.end(), 0.0);
  std::array<std::array<const double*, kLoopAxes>, kLoopAxes> answers = b.answers;
  for (auto& row : answers)
    for (const double*& a : row)
      if (a == nullptr) a = kNoAnswer.data() + kLead;

  // 1. The first kick. Half of it was in the block before: the string's motion has it already. If the stretch
  //    is even, a sample in which the felt pushes has none, neither at its beginning nor at its end.
  const auto halve_kicks = [&x, this]() noexcept BDSM_NONBLOCKING {
    for (std::array<double, at(kMostPlaces)>& kick : x.kick)
      for (int n = 0; n < places_; ++n) kick[at(n)] *= 0.5;
    for (int k = 0; k < kGroup * J; ++k) x.kick_along[at(k)] *= 0.5;
  };
  const auto no_kicks = [&x, this]() noexcept BDSM_NONBLOCKING {
    for (std::array<double, at(kMostPlaces)>& kick : x.kick) std::fill_n(kick.begin(), places_, 0.0);
  };
  const auto kicked = [&]([[maybe_unused]] int m) noexcept BDSM_NONBLOCKING {
    if constexpr (Struck && J == 0)
      return b.felt[m] == 0.0;
    else
      return true;
  };
  // How much of the stretch there is where sample m begins.
  const auto part = [&b](int m) noexcept BDSM_NONBLOCKING {
    return b.starts + (b.ends - b.starts) * kRamp[at(m)];
  };
  Looked before = look<J>(x, squares(x), end, part(0));
  level_ = loudness(x, before);
  kicked(0) ? halve_kicks() : no_kicks();

  alignas(kCacheLine) std::array<std::array<double, kB>, kLoopAxes> felt_by_end{};  // of its own pulls
  std::array<double, kLoopAxes> owed{};    // what the end's moves in the sample before have not done yet
  std::array<double, kLoopAxes> handed{};  // the momentum that the kicks' motion has given the end so far
  kept_ = b.kept;
  end.answer = answers[2][2][0];
  for (int m = 0; m < kB; ++m) {
    // 2. The string to the end of the sample, all but its end's move in it.
    std::array<double, kD> push{};
    if constexpr (Struck)
      for (int t = 0; t < kD; ++t) push[at(t)] = -b.felt[m] * b.share[at(t)];
    const Sums sums = sample<Struck, J == 0>(x, own, owed, push);
    std::array<double, kLoopAxes> free = {sums.free[0], sums.free[1], 0.0};
    if constexpr (J > 0) free[2] = sample_along<J>(x, own_along, owed[2]);
    end.place = fmadd(0.5 * sample_, owed[2], end.place);
    speed_along += owed[2];
    end.place = fmadd(sample_, speed_along, end.place);
    // What the string pulls in this sample, all but what its shape at the end adds; and what is known by
    // that of the end's move along itself.
    std::array<double, kLoopAxes> pulls;
    end.move = b.moves[2][m] + felt_by_end[2][at(m)];
    for (std::size_t t = 0; t < pulls.size(); ++t) {
      pulls[t] = fmadd(rate_, free[t] - handed[t], 0.5 * before.end[t]);
      // The mean has what of the stretch is not there, in the mean over the sample.
      if (t == 2) pulls[t] = fmadd(b.mean, 1.0 - 0.5 * (part(m) + part(m + 1)), pulls[t]);
      end.move = fmadd(answers[2][t][0], pulls[t], end.move);
    }

    // 3. Its shape there: the next kicks. Of what they hand to the end one half belongs to this sample.
    Looked now = look<J>(x, sums, end, part(m + 1));
    end.place = fmadd(0.5 * sample_, now.move, end.place);
    speed_along += now.move;
    if constexpr (Struck && J == 0) {
      const double holds = part(m + 1) * stretch_n_ * now.even * fmadd(0.5 * length_m_, now.even, end.place);
      kept_ = kicked(m) ? holds : std::fmax(kept_, holds);
      if (!kicked(m)) now.push = {};
      // What stands in the room is for the end of this sample and the beginning of the next. After the last
      // there is only an end, and step 5 has that.
      if (const bool next = m + 1 == kB || kicked(m + 1); !kicked(m) || !next)
        kicked(m) || next ? halve_kicks() : no_kicks();
    }
    for (std::size_t t = 0; t < pulls.size(); ++t) {
      pulls[t] = fmadd(rate_, now.push[t], fmadd(0.5, now.end[t], pulls[t]));
      handed[t] = free[t] + now.push[t];
      b.pulls[t][m] = pulls[t];
    }
    before = now;

    // 4. How the end moves by that, from this very sample on. Along itself most of it is done.
    for (std::size_t t = 0; t < owed.size(); ++t) {
      add_answers(felt_by_end[t].data(), answers[t], pulls, m);
      owed[t] = b.moves[t][m] + felt_by_end[t][at(m)];
    }
    owed[2] -= now.move;
  }

  // 5. Half of the last kick still belongs to this block.
  waiting_ = !kicked(kB - 1);
  if (waiting_) return;
  halve_kicks();
  for (int t = 0; t < kD; ++t)
    for (int n = 0; n < places_; ++n)
      own[n / kPlaces * kChunk + (2 * t + 1) * kPlaces + n % kPlaces] += x.kick[at(t)][at(n)];
  for (int k = 0; k < kGroup * J; ++k) own_along[lags_ + k] += x.kick_along[at(k)];
}

/// Declared in the header.
void LoudString::go_on(const Motion& from, const Block& block) noexcept BDSM_NONBLOCKING {
  static_assert(kMostGroups == 6);
  switch (groups_) {
    case 0:
      return go<0>(from, block);
    case 1:
      return go<1>(from, block);
    case 2:
      return go<2>(from, block);
    case 3:
      return go<3>(from, block);
    case 4:
      return go<4>(from, block);
    case 5:
      return go<5>(from, block);
    default:
      return go<6>(from, block);
  }
}

/// Declared in the header; the overview's "How far kicks reach". Every speed that the kicks have made goes
/// into the pulls, so if one of them is not a number, neither is a pull; and that is not less than anything.
void LoudString::pass(const Motion& from, const Block& block) noexcept BDSM_NONBLOCKING {
  go_on(from, block);
  const double most = kMostStretch * stretch_n_;
  int good = 0;
  for (const double* const pulls : block.pulls)
    for (int m = 0; m < kB; ++m) good += std::fabs(pulls[m]) <= most;
  if (good == kLoopAxes * kB) return;
  waiting_ = false;
  for (double* const pulls : block.pulls) std::fill_n(pulls, kB, 0.0);
  std::fill(own_.begin(), own_.end(), 0.0);
  std::fill(own_along_.begin(), own_along_.end(), 0.0);
}

/// Declared in the header.
void LoudString::give(double* state) const noexcept BDSM_NONBLOCKING {
  for (int n = 0; n < partials_; ++n) {
    const int i = n + 1;
    const double* const from = own_.data() + i / kPlaces * kChunk + i % kPlaces;
    for (int t = 0; t < kD; ++t) {
      state[pair_place(n) + t] += from[2 * t * kPlaces];
      state[pair_speed(n) + t] += from[(2 * t + 1) * kPlaces];
    }
  }
}

/// Declared in the header.
void LoudString::give_along(double* state) const noexcept BDSM_NONBLOCKING {
  for (int k = 1; k <= along_; ++k)
    for (int t = 0; t < kD; ++t) {
      state[pair_place(k - 1) + t] += own_along_[at(k)];
      state[pair_speed(k - 1) + t] += own_along_[at(lags_ + k)];
    }
}

// ===========================================================================================================
// Without a pass
// ===========================================================================================================

/// Declared in the header; the overview's "Without a pass".
double LoudString::mean(const double* state,
                        const std::array<double, kPairDirections>& speed) const noexcept BDSM_NONBLOCKING {
  std::array<double, kD> sum{};
  for (int n = 0; n < partials_; ++n) {
    const Turn& x = turn_[at(n)];
    const double *const place = state + pair_place(n), *const fast = state + pair_speed(n);
    for (int t = 0; t < kD; ++t) {
      const double q = place[t], v = fmadd(x.share, speed[at(t)], fast[t]);
      sum[at(t)] = fmadd(x.slope, fmadd(x.still * v, v, q * q), sum[at(t)]);
    }
  }
  return 0.125 * stretch_n_ * (sum[0] + sum[1]);
}

/// Declared in the header; the overview's "Without a pass". With h the tangent of half an angle, its cosine
/// is (1 - h^2) / (1 + h^2) and its sine 2 h / (1 + h^2), and these two make a turn that keeps the partial's
/// energy whatever h is. That h is taken for half the angle itself makes the angle too small by two
/// thousandths of itself where a partial of 8 kHz is pulled more tightly by a hundredth of the tension, and
/// by less elsewhere.
void LoudString::glide(double* state, const std::array<double, kPairDirections>& speed,
                       double pull) const noexcept BDSM_NONBLOCKING {
  const double own = 0.0625 * stretch_n_;
  for (int n = 0; n < partials_; ++n) {
    const Turn& x = turn_[at(n)];
    double *const place = state + pair_place(n), *const fast = state + pair_speed(n);
    for (int t = 0; t < kD; ++t) {
      // Its speed beyond what the end's motion makes of it.
      const double still = x.share * speed[at(t)], q = place[t], v = fast[t] + still;
      const double h = x.ahead * fmadd(own * x.slope, fmadd(x.still * v, v, q * q), pull);  // times w_n
      const double square = h * h * x.still, by = 1.0 / (1.0 + square), less = 1.0 - square;
      place[t] = by * fmadd(less, q, 2.0 * h * x.still * v);
      fast[t] = fmadd(by, fmadd(less, v, -2.0 * h * q), -still);
    }
  }
}

}  // namespace bdsm
