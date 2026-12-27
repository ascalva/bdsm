// -- Junctions / PairDamper: the numbers of a string under a moving felt, with 32 digits, rounded once ------
// OBJECT:    make_pair_tables: from a bank's coefficients, the weights and levers of the felt's points and
//            the felt's strength at rest everything that pair_damper.hpp's loops read.
// INVARIANT: every number is worked out in la::Dd and rounded to double once, at the end; what has to agree
//            with other numbers of the table (the way out, what a point gives way) is worked out from those
//            as they were rounded; places beyond the last partial are zero.
// ENFORCED:  test: test_pair_damper.cpp ("a block under the felt is the string's own small steps", "with the
//            felt at rest a block is exact for any moves" and "moves and pulls taken in by themselves", which
//            together read every column and row; "the way out undoes the rounding of a whole block");
//            structural (put() is the only way into the columns).
// SEE:       pair_damper.hpp (the formulas and their derivation); ../resonators/block_maps.hpp (a partial's
//            small step and its sample); ../resonators/block_touch.cpp (the same string by sums over time);
//            la/dd.hpp.
//
// The order of the work. One pass over the partials (steps 2a to 2e) writes each one's columns and adds its
// part to what the points hear of a push and of a move of the row. Then the felt's own numbers are known (3),
// and the resting felt's answer to a move can be worked out, pull after pull (4). A second pass (5) lets the
// move go through every partial once more, now with those pulls beside it: what is left at the end is what
// take_rested() adds, and what the string pushes on the way are its answers.
//
// One move is enough for all samples of a block. A move in sample m has the B - 1 - m samples after it to
// run. So the move in sample 0 is followed, and what it has left after r samples is the table's row for a
// move in sample B - 1 - r.

#include "bdsm/junctions/pair_damper.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

#include "bdsm/la/dd.hpp"

#include "../resonators/block_maps.hpp"

namespace bdsm {

namespace {

using la::Dd;
using la::Dd2x2;

/// An index as the arrays take it.
constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

/// A partial's place and speed, or a change of both.
struct Motion {
  Dd q = 0.0;  ///< the place
  Dd v = 0.0;  ///< the speed
};
/// a x: the motion one step of the map a later.
Motion operator*(const Dd2x2& a, const Motion& x) noexcept {
  return {a.qq * x.q + a.qv * x.v, a.vq * x.q + a.vv * x.v};
}
/// a's determinant: by what factor it stretches areas.
Dd determinant(const Dd2x2& a) noexcept { return a.qq * a.vv - a.qv * a.vq; }
/// The map that undoes a.
Dd2x2 inverse(const Dd2x2& a) noexcept {
  const Dd det = determinant(a);
  return {a.vv / det, -(a.qv / det), -(a.vq / det), a.qq / det};
}

/// The making of one table: the steps of the overview, with the sums that grow from partial to partial.
template <int B>
class Maker {
 public:
  /// For the string and points of `source` and a felt of strength `resting`, into `out`.
  Maker(const TouchSource& source, double resting, PairTables<B>& out) noexcept
      : source_(source), s_(*source.partials), out_(out), resting_(resting) {}

  /// All steps in their order.
  void make() noexcept {
    clear();
    const std::size_t partials = s_.mass.size();
    // 1. Which chunks are careful, in a small step and in a sample.
    out_.slow = slow_chunks(partials, [this](std::size_t i) noexcept { return small_step(s_, i); });
    out_.slow_moves =
        slow_chunks(partials, [this](std::size_t i) noexcept { return sample_step(s_, i).map; });
    // 2. Partial by partial: the columns, and what the points hear.
    for (std::size_t i = 0; i < partials; ++i) {
      put_step(i);
      put_ways(i);
      put_row(i);
      put_moves(i);
      hear(i);
    }
    put_felt();                                                 // 3
    answer_move();                                              // 4
    for (std::size_t i = 0; i < partials; ++i) follow_move(i);  // 5
    put_answers();
  }

 private:
  /// Small steps in a block, at most.
  static constexpr std::size_t kSteps = at(B) * at(kMaxTouchSteps);
  /// A number for each small step of a block.
  using Row = std::array<Dd, kSteps>;

  /// Everything zero: a table that is made again may have had a second point, and the places that fill up the
  /// last chunk are never written.
  void clear() noexcept {
    std::fill(out_.columns.begin(), out_.columns.end(), 0.0);
    std::fill(out_.back.data.begin(), out_.back.data.end(), 0.0);
    std::fill(out_.left.begin(), out_.left.end(), 0.0);
    out_.give = {}, out_.lever = {}, out_.carried = {}, out_.gives_fast = {}, out_.answers = {};
    out_.row_to_points = {}, out_.row_to_held = 0.0;
  }

  /// Rounds x into a column of partial i, and returns it as it stands there now.
  double put(std::size_t i, PairColumn column, Dd x) noexcept {
    return out_.columns[i / kBlockLanes * at(kPairTableChunk) + at(column) * kBlockLanes + i % kBlockLanes] =
               x.hi;
  }
  /// A number of partial i that stands in its column already.
  [[nodiscard]] Dd get(std::size_t i, PairColumn column) const noexcept {
    return out_.columns[i / kBlockLanes * at(kPairTableChunk) + at(column) * kBlockLanes + i % kBlockLanes];
  }
  /// Whether partial i is in one of the first `slow` chunks.
  static bool in_first(std::size_t i, int slow) noexcept { return i / kBlockLanes < at(slow); }
  /// w_p of partial i at point p.
  [[nodiscard]] Dd weight(int p, std::size_t i) const noexcept { return source_.weight[at(p)][i]; }
  /// w psi_pj: what point p takes of the row's speed in small step j of a sample.
  [[nodiscard]] Dd lever(int p, int j) const noexcept {
    return Dd(s_.weight) * Dd(source_.lever[at(p)][at(j)]);
  }

  /// 2a. What a small step reads: the two equations' coefficients, the points' weights, the push on the row.
  void put_step(std::size_t i) noexcept {
    const Dd r = la::sqrt(Dd(s_.y0[i]));
    put(i, kPairKeep, Dd(1.0) - Dd(s_.delta[i]));
    put(i, kPairTurn, -(Dd(2.0) * Dd(s_.half) * Dd(s_.c_q[i])));
    put(i, kPairLoss, -Dd(s_.delta[i]));
    const Dd end = put(i, kPairEnd, Dd(s_.weight) * Dd(s_.end[i]) / Dd(s_.sample) * r);
    for (int p = 0; p < source_.places; ++p) {
      // What a point gives way, and what a pull gives the fast partials, are sums over the weights as they
      // stand in the table: then S+ = H + Y e holds for the numbers that the loops use.
      const Dd W = put(i, p == 0 ? kPairAtOne : kPairAtTwo, weight(p, i) * r);
      give_[at(p)] += W * W;
      if (!in_first(i, out_.slow)) gives_fast_[at(p)] += end * W;
    }
  }

  /// 2b. The way in; and the way out, which undoes what the rounding of this partial's coefficients does to
  /// it in a block.
  void put_ways(std::size_t i) noexcept {
    const Dd one = 1.0;
    const Dd r = la::sqrt(Dd(s_.y0[i]));
    const Dd c_q = s_.c_q[i];
    const Dd in = put(i, kPairIn, one / r);
    const Dd bend_q = put(i, kPairBendQ, -(c_q / r));
    const Dd bend_v = put(i, kPairBendV, -(Dd(s_.half) * c_q / r));
    const Dd2x2 enter{0.0, in, bend_q, bend_v};
    // One small step as the loops take it, on V and Z. A slow partial at one small step a sample adds
    // -delta V to V: there 1 - delta is not the rounded one.
    const bool by_loss = in_first(i, out_.slow) && s_.steps == 1;
    const Dd keep = by_loss ? one + get(i, kPairLoss) : get(i, kPairKeep);
    const Dd turn = get(i, kPairTurn);
    const Dd2x2 step{keep, one, turn * keep, one + turn};
    const int F = s_.steps * B;
    const Dd2x2 block = la::power(step, F);
    Dd2x2 out = inverse(enter);
    // A partial that swings loses the same share of its place as of its speed, so a whole block can be undone
    // in 32 digits. One that only creeps back has a fast way and a slow one, and after a block nothing is
    // left of the fast one. And some lose so much in a block that hardly anything is left of either (less
    // than 1e-30 of the motion, whose square the determinant is). Those keep the plain way out: what the
    // rounding does to them dies away with them.
    const Dd trace = step.qq + step.vv;
    const bool swings = (trace * trace - Dd(4.0) * keep).hi < 0.0;
    if (swings && determinant(block).hi > 1e-60)
      out = la::power(small_step(s_, i), F) * inverse(block * enter);
    put(i, kPairPlaceV, out.qq), put(i, kPairRestPlaceV, out.qq.lo);
    put(i, kPairPlaceZ, out.qv), put(i, kPairRestPlaceZ, out.qv.lo);
    put(i, kPairSpeedV, out.vq), put(i, kPairRestSpeedV, out.vq.lo);
    put(i, kPairSpeedZ, out.vv);
  }

  /// 2c. A move of the row for press(): what it has left in the partial at the end of its sample, by the way
  /// in, and the partial's part of what that adds to the points' speeds and to the momentum against the end.
  void put_row(std::size_t i) noexcept {
    const SampleStep sample = sample_step(s_, i);
    const Dd v = put(i, kPairRowV, get(i, kPairIn) * sample.bv);
    put(i, kPairRowZ, get(i, kPairBendQ) * sample.bq + get(i, kPairBendV) * sample.bv);
    row_to_points_[0] += get(i, kPairAtOne) * v;
    row_to_points_[1] += get(i, kPairAtTwo) * v;
    // At one small step a sample the slow partials' part of the push is a sum of its own.
    if (s_.steps > 1 || !in_first(i, out_.slow)) row_to_held_ += get(i, kPairEnd) * v;
  }

  /// 2d. The row's moves on the free string: six columns of a free string's table, whose maker writes them
  /// into a chunk of its own first.
  void put_moves(std::size_t i) noexcept {
    std::array<double, at(kBlockChunk)> table{};
    std::array<Dd, at(B)> unused{};  // the free string's answers, which are in its own table
    const SampleStep x = sample_step(s_, i);
    put_partial(std::span<double>(table), 0, in_first(i, out_.slow_moves), x.map, x.bq, x.bv, x.gq, x.gv,
                unused);
    const auto copy = [&](PairColumn to, BlockColumn from) noexcept {
      put(i, to, table[at(from) * kBlockLanes]);
    };
    copy(kPairMoveTrace, kTrace), copy(kPairMoveDet, kDet);
    copy(kPairMoveLastQ, kLastQ), copy(kPairMoveLastV, kLastV);
    copy(kPairMoveBeforeQ, kBeforeQ), copy(kPairMoveBeforeV, kBeforeV);
  }

  /// 2e. A push of 1 N at a point in a small step has left (h, 1) y0 w_p in the partial, and a move of the
  /// row by 1 m/s what sample_step() says. Both run on alone, and the points hear twice the mean speed.
  void hear(std::size_t i) noexcept {
    const Dd2x2 A = small_step(s_, i);
    const SampleStep sample = sample_step(s_, i);
    Motion push{Dd(s_.y0[i]) * Dd(s_.half), Dd(s_.y0[i])};
    Motion move{sample.bq, sample.bv};
    for (std::size_t f = 0; f < at(s_.steps * B); ++f) {
      const Motion push_next = A * push;
      const Motion move_next = A * move;
      for (int p = 0; p < source_.places; ++p) {
        for (int q = 0; q <= p; ++q)
          heard_[at(touch_pair(q, p))][f] += weight(q, i) * weight(p, i) * (push.v + push_next.v);
        moved_[at(p)][f] += weight(p, i) * (move.v + move_next.v);
      }
      push = push_next;
      move = move_next;
    }
  }

  /// 3. The felt's numbers for press(), and the row's.
  void put_felt() noexcept {
    out_.row_to_held = row_to_held_.hi;
    for (int p = 0; p < source_.places; ++p) {
      out_.give[at(p)] = give_[at(p)].hi;
      out_.gives_fast[at(p)] = gives_fast_[at(p)].hi;
      out_.row_to_points[at(p)] = row_to_points_[at(p)].hi;
      for (int j = 0; j < s_.steps; ++j) {
        out_.lever[at(p)][at(j)] = (Dd(2.0) * lever(p, j)).hi;
        out_.carried[at(p)][at(j)] = (lever(p, j) / Dd(static_cast<double>(s_.steps))).hi;
      }
    }
  }

  /// 4. The resting felt's pulls after a move of the row by 1 m/s, small step by small step: what a point
  /// hears of the move and of every pull so far, through the felt's law.
  void answer_move() noexcept {
    const int points = source_.places;
    const Dd half = Dd(0.5) * Dd(resting_);
    for (int f = 0; f < s_.steps * B; ++f)
      for (int p = 0; p < points; ++p) {
        Dd hears = moved_[at(p)][at(f)] + Dd(2.0) * lever(p, f % s_.steps);
        for (int g = 0; g < f; ++g)
          for (int q = 0; q < points; ++q)
            hears +=
                heard_[at(touch_pair(std::min(p, q), std::max(p, q)))][at(f - 1 - g)] * pulled_[at(q)][at(g)];
        pulled_[at(p)][at(f)] = -(half / (Dd(1.0) + half * give_[at(p)]) * hears);
        out_.back.row(p)[f] = pulled_[at(p)][at(f)].hi;
      }
  }

  /// 5. A move in sample 0 goes through partial i with the resting felt's pulls beside it. What it has left
  /// after r samples goes into the table, and what the partial pushes on its way into the answers.
  void follow_move(std::size_t i) noexcept {
    const Dd2x2 A = small_step(s_, i);
    const SampleStep sample = sample_step(s_, i);
    const Dd end = Dd(s_.weight) * Dd(s_.end[i]) / Dd(s_.sample);
    const Dd y0 = s_.y0[i];
    Motion x{sample.bq, sample.bv};
    for (int r = 0; r < B; ++r) {
      const std::size_t row = (i / kBlockLanes * at(B) + at(B - 1 - r)) * 2 * kBlockLanes + i % kBlockLanes;
      out_.left[row] = x.q.hi;
      out_.left[row + kBlockLanes] = x.v.hi;
      if (r == B - 1) break;
      const Dd before = x.v;
      for (int j = 0; j < s_.steps; ++j) {
        Dd push = 0.0;
        for (int p = 0; p < source_.places; ++p) push += weight(p, i) * pulled_[at(p)][at(r * s_.steps + j)];
        x = A * x;
        // At one small step a sample the pull of this very sample is not in the push on the row.
        if (s_.steps == 1) answers_[at(r + 1)] += end * (x.v - before);
        x.q += y0 * Dd(s_.half) * push;
        x.v += y0 * push;
      }
      if (s_.steps > 1) answers_[at(r + 1)] += end * (x.v - before);
    }
  }

  /// The answers, less what the string's end carries of the pulls by itself (at one small step a sample that
  /// is left out together with the pull's part in the partials).
  void put_answers() noexcept {
    const int K = s_.steps;
    for (int r = 1; r < B; ++r) {
      Dd answer = answers_[at(r)];
      if (K > 1)
        for (int p = 0; p < source_.places; ++p)
          for (int j = 0; j < K; ++j)
            answer += -(lever(p, j) / Dd(static_cast<double>(K)) * pulled_[at(p)][at((r - 1) * K + j)]);
      out_.answers[at(r)] = answer.hi;
    }
  }

  const TouchSource& source_;  ///< the string's points
  const BlockSource& s_;       ///< its partials, and its place in the sample
  PairTables<B>& out_;         ///< the table
  double resting_;             ///< the felt's strength at rest [kg/s]

  std::array<Dd, kPairPoints> give_{};           ///< Y_p so far
  std::array<Dd, kPairPoints> gives_fast_{};     ///< sum E W_p over the fast partials so far
  std::array<Dd, kPairPoints> row_to_points_{};  ///< what a move of the row adds to S_p, so far
  Dd row_to_held_ = 0.0;                         ///< and to the momentum against the end
  /// What a point hears f + 1 small steps after a push of 1 N at a point [s/kg]: a row for each pair of
  /// points (touch_pair).
  std::array<Row, kPairPoints*(kPairPoints + 1) / 2> heard_{};
  /// What a point hears f small steps after the sample of a move of the row by 1 m/s, but for its own lever.
  std::array<Row, kPairPoints> moved_{};
  std::array<Row, kPairPoints> pulled_{};  ///< the resting felt's pulls there [N]
  std::array<Dd, at(B)> answers_{};        ///< what the partials push r samples after the move, so far [N]
};

}  // namespace

/// Declared in pair_damper.hpp.
template <int B>
void make_pair_tables(const TouchSource& source, double resting, PairTables<B>& out) noexcept {
  Maker<B>(source, resting, out).make();
}

template void make_pair_tables<16>(const TouchSource&, double, PairTables<16>&) noexcept;
template void make_pair_tables<32>(const TouchSource&, double, PairTables<32>&) noexcept;

}  // namespace bdsm
