// -- Resonators / block touch: the numbers of a touched string's block, with 32 digits, rounded once --------
// OBJECT:    make_touch_tables: from a bank's coefficients and the places' weights and levers the columns
//            that block_touch.hpp's passes read, and the short sums' rows.
// INVARIANT: every number is worked out in la::Dd and rounded to double once, at the end; places beyond
//            the last partial stay zero.
// ENFORCED:  test: test_block_dampers.cpp ("a damped block is the string's own small steps", every row of the
//            short sums against pushes and moves let through the string one at a time); structural (put() is
//            the only way into the table).
// SEE:       block_touch.hpp (the formulas and their derivation); block_tables.cpp (a free string's tables);
//            ADR-0017 A.2, A.3; la/dd.hpp.
//
// Per partial, in this order: the bank's small step as a 2 x 2 map; the recursion's two numbers and the map
// over the block; what a push and a jump of the end leave in the tail's running numbers; and last the
// partial's part of the short sums, by letting a push and a move run through the block once. When all
// partials are in, the levers' shares are added and the sums are rounded.

#include "bdsm/resonators/block_touch.hpp"

#include <array>
#include <cstddef>
#include <span>

#include "bdsm/la/dd.hpp"

#include "block_maps.hpp"

namespace bdsm {

namespace {

using la::Dd;
using la::Dd2x2;

/// Samples in the longest block that tables are made for (block_size_ok).
constexpr std::size_t kLongest = 32;
/// Most small steps in it.
constexpr std::size_t kMostSteps = kLongest * static_cast<std::size_t>(kMaxTouchSteps);

/// A partial's place and speed, or a change of both.
struct Pair {
  Dd q = 0.0;  ///< the place
  Dd v = 0.0;  ///< the speed
};
/// a x: the pair one step of the map a later.
Pair operator*(const Dd2x2& a, const Pair& x) noexcept {
  return {a.qq * x.q + a.qv * x.v, a.vq * x.q + a.vv * x.v};
}

/// The sums over the partials, still with all their digits.
struct Sums {
  std::array<std::array<Dd, kMostSteps>, kMaxTouchPlaces*(kMaxTouchPlaces + 1) / 2> heard{};
  std::array<std::array<Dd, kMostSteps>, kMaxTouchPlaces> moved{};
  /// What a push of 1 N at a place has given to the end, w sum_n M_n v_n / T, r small steps after it [N/N].
  std::array<std::array<Dd, kMostSteps>, kMaxTouchPlaces> given{};
  std::array<Dd, kLongest> free{};
};

}  // namespace

/// Declared in block_touch.hpp. One pass over the partials (steps 2 to 6) gives each its coefficients and
/// adds what it says to the short sums, which are rounded at the end.
template <int B>
int make_touch_tables(const TouchSource& source, std::span<double> table, const TouchSums& out) noexcept {
  const BlockSource& s = *source.partials;
  const std::size_t partials = s.mass.size();
  const int P = source.places;
  const int K = s.steps;
  const int F = K * B;
  const auto at = [](int i) noexcept { return static_cast<std::size_t>(i); };

  // 1. Which chunks go by differences: all up to the last one that holds a partial slow in a small step.
  const int slow = slow_chunks(partials, [&s](std::size_t i) noexcept { return small_step(s, i); });

  Sums sums;
  const Dd one = 1.0;
  const Dd w = s.weight;
  const Dd T = s.sample;
  for (std::size_t i = 0; i < partials; ++i) {
    const auto put = [&table, i, P](int column, Dd x) noexcept {
      table[i / kBlockLanes * static_cast<std::size_t>(touch_chunk(P)) +
            static_cast<std::size_t>(column) * kBlockLanes + i % kBlockLanes] = x.hi;
    };
    const bool by_differences = static_cast<int>(i / kBlockLanes) < slow;

    // 2. The small step: the recursion's two numbers, the next speed, the map over the block as two doubles
    //    an entry.
    const Dd2x2 A = small_step(s, i);
    const Dd t = A.qq + A.vv;
    const Dd p = A.qq * A.vv - A.qv * A.vq;
    put(kTouchTrace, by_differences ? -la::by_difference(A) : t);
    put(kTouchDet, by_differences ? p : -p);
    put(kTouchNextQ, A.vq);
    put(kTouchNextV, by_differences ? A.vv - one : A.vv);
    const Dd2x2 AF = la::power(A, F);
    put(kTouchMapQQ, AF.qq), put(kTouchRestQQ, AF.qq.lo);
    put(kTouchMapQV, AF.qv), put(kTouchRestQV, AF.qv.lo);
    put(kTouchMapVQ, AF.vq), put(kTouchRestVQ, AF.vq.lo);
    put(kTouchMapVV, AF.vv), put(kTouchRestVV, AF.vv.lo);

    // 3. What the tail's running numbers leave: beta S(F-1) + g S(F-2), with g = (A - t) beta. By differences
    //    the second is S(F-1) - S(F-2) instead, so g joins beta and enters once more with a minus.
    const Pair beta{Dd(s.y0[i]) * Dd(s.half), Dd(s.y0[i])};
    const Pair g{(A.qq - t) * beta.q + A.qv * beta.v, A.vq * beta.q + (A.vv - t) * beta.v};
    put(kTouchLastQ, by_differences ? beta.q + g.q : beta.q), put(kTouchBeforeQ, by_differences ? -g.q : g.q);
    put(kTouchLastV, by_differences ? beta.v + g.v : beta.v), put(kTouchBeforeV, by_differences ? -g.v : g.v);

    // 4. The end's move: half of it as the partial's speed takes it. At one small step a sample the engine
    //    writes the whole move as a push on the partial, through the bank's y0; two such halves are the same
    //    number but for its last digit, and the table takes the engine's.
    const Dd M = s.end[i];
    const Dd kick = K == 1 ? -(w * M * Dd(s.y0[i]) / T / (one + A.vv)) : -(Dd(0.5) * w * M / Dd(s.mass[i]));
    put(kTouchKick, kick);
    //    As a jump of the running numbers: beta last + g before = (0, kick).
    const Dd det = beta.q * g.v - beta.v * g.q;
    const Dd last = -(kick * g.q) / det;
    const Dd before = kick * beta.q / det;
    put(kTouchJumpLast, last);
    //    and what the next running number gets of it: t last - p before, or by how much that differs from
    //    last.
    put(kTouchJumpNext, by_differences ? t * last - p * before - last : t * last - p * before);

    // 5. The places' weights, and the end's.
    const Dd end = w * M / T;
    put(kTouchEnd, end);
    std::array<Dd, kMaxTouchPlaces> weight{};
    for (int k = 0; k < P; ++k) {
      weight[at(k)] = source.weight[at(k)][i];
      put(kTouchAt + k, weight[at(k)]);
    }

    // 6. The short sums. A push of 1 N at small step 0 has left x = weight beta; a move of the row by 1 m/s
    // in
    //    sample 0 has left z = (A^K + 1) (0, kick). Both run on alone. A place hears the speed at a small
    //    step's start and at its end; the end hears how much the speed grows over a sample.
    Pair x = beta;
    Pair z = la::power(A, K) * Pair{0.0, kick};
    z.v = z.v + kick;
    for (int r = 0; r < F; ++r) {
      const Pair x1 = A * x;
      const Pair z1 = A * z;
      const Dd x_heard = x.v + x1.v;
      const Dd z_heard = z.v + z1.v;
      for (int k = 0; k < P; ++k) {
        for (int l = 0; l <= k; ++l)
          sums.heard[at(touch_pair(l, k))][at(r)] += weight[at(l)] * weight[at(k)] * x_heard;
        sums.moved[at(k)][at(r)] += weight[at(k)] * z_heard;
        sums.given[at(k)][at(r)] += weight[at(k)] * (end * x.v);
      }
      if (r % K == 0 && r > 0) sums.free[at(r / K)] += end * z.v;  // after sample r / K, the move in sample 0
      if (r == 0) sums.free[0] += end * z.v;
      x = x1;
      z = z1;
    }
  }

  // 7. The levers' shares: a place takes psi_pj of the end's speed, twice its mean over the small step, and
  //    hands the same share of its push to the end, the mean over the small steps of the sample.
  for (int k = 0; k < P; ++k) {
    const auto lever = [&](int j) noexcept { return Dd(source.lever[at(k)][at(j)]); };
    double* const moved = out.moved.row(k);
    for (int r = 0; r < F; ++r) moved[r] = (sums.moved[at(k)][at(r)] + Dd(2.0) * w * lever(r % K)).hi;
    for (int j = 0; j < K; ++j) {
      double* const pushed = out.pushed.row(k * K + j);
      const auto& given = sums.given[at(k)];
      // Within the sample itself. At one small step a sample the two shares cancel, and the engine's step
      // takes the exact zero (CBString: G = 0 for a port that keeps its touches).
      pushed[0] = K == 1 ? 0.0 : (given[at(K - 1 - j)] - w * lever(j) / Dd(static_cast<double>(K))).hi;
      for (int r = 1; r < B; ++r) pushed[r] = (given[at(K * r + K - 1 - j)] - given[at(K * r - 1 - j)]).hi;
    }
    for (int l = 0; l <= k; ++l) {
      double* const heard = out.heard.row(touch_pair(l, k));
      for (int r = 0; r < F; ++r) heard[r] = sums.heard[at(touch_pair(l, k))][at(r)].hi;
    }
  }
  out.free[0] = 0.0;
  for (int r = 1; r < B; ++r) out.free[at(r)] = (sums.free[at(r)] - sums.free[at(r - 1)]).hi;
  return slow;
}

template int make_touch_tables<8>(const TouchSource&, std::span<double>, const TouchSums&) noexcept;
template int make_touch_tables<16>(const TouchSource&, std::span<double>, const TouchSums&) noexcept;
template int make_touch_tables<32>(const TouchSource&, std::span<double>, const TouchSums&) noexcept;

}  // namespace bdsm
