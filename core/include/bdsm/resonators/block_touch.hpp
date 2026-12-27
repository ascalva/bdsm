#pragma once
// -- Resonators / block touch: a string that something touches, B samples in one visit -------------------
// OBJECT:    the loops over a string's partials for a block of B samples in which something acts on the
//            string at one to three places (the two points of a damper's felt, a hammer) in each of the K
//            small steps of a sample: the head (how every place moves, and what the string's end pushes, if
//            nothing acts and the bridge moves on evenly) and the tail (the pushes at the places and the
//            bridge's moves taken into every partial's place and speed); the columns that they read; and the
//            short sums, which say what a push at one place does at the others and at the end.
// INVARIANT: head, short sums and tail are the string's own small step taken K B times, exactly in exact
//            arithmetic, whatever the pushes are; every sum has one order, written in the source, so a
//            build gives the same bits at every vector width; inert places of a table (all zero) add
//            nothing; every number of the tables is worked out with 32 digits and rounded once; the kernels
//            never allocate, lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_block_dampers.cpp ("a damped block is the string's own small steps", against the
//            step in 32 digits; "the same bits at width 1"), and test_block_key.cpp for three places at once;
//            static: the static_asserts on B, P and W, and BDSM_NONBLOCKING, by -Werror=function-effects in
//            the tests wherever the compiler has it.
// SEE:       ADR-0017 A.2 (a damper in a block), A.3 (the rounding); block_kernels.hpp (a free string's
//            blocks, whose ideas and words are used here: head, tail, slow partials, chunks);
//            junctions/block_damper.hpp and junctions/block_key.hpp (who find the pushes of a damper's felt
//            and of a hammer's); junctions/substep.hpp (small steps inside a sample, and the levers);
//            cb_string.hpp (a string between its fixed ends).
//
// The question. A damper's felt pulls at all partials of its string at once, and it pulls as hard as the
// string moves there, in every small step. So the partials no longer run ahead by themselves: each step needs
// the pull, and the pull needs all partials. That is why such a string is stepped small step by small step
// today. But only very few numbers tie the partials together, one per place and small step. If they were
// known, every partial could run through the block alone. So they are found first, without the partials.
//
// What acts, and what is heard. Let x = (q, v) be a partial's place and its speed as seen from the string's
// end, A the map of one small step of tau = T / K, w_p its weight at place p, and e_p(i) the push there in
// small step i of the block, i = 0 .. F - 1 with F = K B. A push of 1 N on a partial of weight 1 leaves
// beta = y0 (tau / 2, 1) in x. While the bridge moves on evenly,
//
//   x(i + 1) = A x(i) + beta sum_p w_p e_p(i)
//
// What a felt needs of the string is twice the mean speed of the place in the small step, without the push of
// that very step: "what the place hears". It is the place's speed at the step's start and at its end, and the
// share that the place takes of the speed v_b of the string's end, its lever psi_pj (j = i mod K;
// substep.hpp, "A lever per sub-step"):
//
//   s_p(i) = 2 psi_pj v_b + sum_n w_p (v(i) + v(i + 1))
//
// The equations are linear. So what a place hears splits into what it would hear if nothing acted in the
// block, and what the pushes and the bridge's moves of this block have added so far:
//
//   s_p(i) = s0_p(i) + sum_{k < i} sum_q heard_pq(i - 1 - k) e_q(k) + sum_{l < m} moved_p(i - K (l + 1)) d(l)
//            -- head     -- the string's answers to earlier pushes --    -- and to the bridge's moves --
//
// with m the sample of small step i and d(l) the change of the bridge row's speed in sample l. The two rows
// of answers do not depend on what happens. They are worked out once, when the table is made (TouchSums):
//
//   heard_pq(r)   what place p hears r + 1 small steps after a push of 1 N at place q         [s/kg]
//   moved_p(r)    what it hears in small step r after the sample in which the row's speed changed by 1 m/s
//
// And the row feels the pushes. pushed_pj(r) is what a push of 1 N at place p in small step j of a sample
// adds to the string's push on the row r samples later. r = 0 is the same sample; the lever's share, which
// the end carries at once, is in it.
//
// So a block runs like this:
//
//   head           s0_p(i) for every small step, y0(m) for every sample             this file
//   the pushes     e_p(i) as far as they follow from s0, and what they push           whoever acts
//   sample by      y(m) = y0(m) + what the pushes push + what the bridge's            whoever solves the
//   sample         moves so far have caused, then the bridge, which gives d(m)        bridge
//   the pushes     what the moves add to them                                        whoever acts
//   tail           x(F) from x(0), the pushes and the moves                          this file
//
// No place feels the bridge's move in the sample in which it happens, and what a push does at the bridge is
// in `pushed` alone: that is what ADR-0016 gave the piano's strings ("a touch stays in its string"), and what
// this form rests on. A string whose places do not keep their touches is refused by whoever makes the table.
//
// Short sums. Every one of these sums has the same form: a row of answers against the inputs so far, by their
// distance in time. short_sums forms eight results at once. For the first ones of the eight some of the
// inputs are still to come; the row reads zeros there (TimeRows).
//
// The head runs on speeds. A partial's speed obeys the equation that its map satisfies,
//
//   v(i + 1) = t v(i) - p v(i - 1)        t the trace of A, p its determinant
//
// or, for a slow partial, the same by differences u(i + 1) = v(i + 1) - v(i) (block_kernels.hpp says why):
//
//   u(i + 1) = p u(i) - e v(i),   v(i + 1) = v(i) + u(i + 1),   e = 1 + p - t
//
// So one recursion serves all that is asked for. Its values, weighted and summed over the partials, are the
// places' speeds at the small steps' edges. And by how much it grows in a sample, times w M_n / T, is the
// partial's part of the string's push on the row, w the string's share of the row's speed. The growth of a
// slow partial is added up from its differences, which keeps the digits that a difference of two nearly equal
// speeds would lose.
//
// The tail. A push enters along beta, so what the pushes leave is carried by two running numbers per partial,
// as in block_kernels.hpp:
//
//   S(i) = sum_p w_p e_p(i) + t S(i - 1) - p S(i - 2),    x = A^F x(0) + beta S(F - 1) + g S(F - 2)
//
// with g = (A - t) beta. The bridge's move enters otherwise. With small steps the end's speed jumps by w d /
// 2 at a sample's start and by w d / 2 at its end, and every jump takes kick = -c_n w / 2 per unit of d off
// the partial's speed, c_n = M_n / m_n. Between two samples that is one jump, J = d(m - 1) + d(m). In the two
// running numbers a jump of the state by (0, kick) is (last, before), the solution of
//
//   beta last + g before = (0, kick)
//
// It would be added to both, and the small step after it taken from there. Both in one, so that nothing
// waits:
//
//   S(i) = sum_p w_p e_p(i) + next J + t S(i - 1) - p S(i - 2),    next = t last - p before
//   S(i - 1) becomes S(i - 1) + last J
//
// The first half jump of the block and the last are taken on the state itself.
//
//   kind   kTouchTrace  kTouchDet  the head's a and b          the tail's a and b            kTouchJumpNext
//   fast   t            -p         v(i) and v(i + 1)           S(i) and S(i - 1)             next
//   slow   -e           p          v(i) and v(i + 1) - v(i)    S(i) and S(i) - S(i - 1)      next - last
//
// Lanes. Partials lie in chunks of kBlockLanes as in block_kernels.hpp, every column of a chunk beside the
// others. The head's sums over the partials are kept in kSumLanes = 2 lanes, the even partials in one and the
// odd ones in the other, one after the other; that needs few loads and stores for the many sums. So the head
// runs on vectors of two lanes at most, everywhere.
//
// The number of small steps is an argument and not part of the type: the loop over them costs nothing beside
// what it does.
//
// Not here: the pushes themselves (block_damper.hpp for a damper that rests on the string, block_key.hpp for
// a hammer that strikes it); the bridge; free strings, which need one step a sample and half the work.

#include <array>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// Sizes, and the columns of a chunk
// ===========================================================================================================

/// Most places at which something may act on a string in a block: a felt's two points and a hammer.
inline constexpr int kMaxTouchPlaces = 3;
/// Most small steps in a sample that a touched string takes in blocks. ADR-0002's table goes to 8.
inline constexpr int kMaxTouchSteps = 8;

/// The columns of a chunk, kBlockLanes doubles each, in the order in which they lie; the overview has the
/// formulas. The first four are where block_kernels.hpp has them.
enum TouchColumn : int {
  kTouchTrace = kTrace,  ///< fast: t, the trace of the small step's map A; slow: -e = t - 1 - p
  kTouchDet = kDet,      ///< fast: -p, minus its determinant; slow: p
  kTouchMapQQ,           ///< (A^F)_qq, rounded
  kTouchMapQV,           ///< (A^F)_qv [s]
  kTouchMapVQ,           ///< (A^F)_vq [1/s]
  kTouchMapVV,           ///< (A^F)_vv
  kTouchRestQQ,          ///< what the rounding of (A^F)_qq lost; the next three likewise
  kTouchRestQV,          ///< of (A^F)_qv
  kTouchRestVQ,          ///< of (A^F)_vq
  kTouchRestVV,          ///< of (A^F)_vv
  kTouchLastQ,           ///< what the tail's a leaves in q: fast beta_q; slow beta_q + g_q, g = (A - t) beta
  kTouchLastV,           ///< and in v
  kTouchBeforeQ,         ///< what the tail's b leaves in q: fast g_q; slow -g_q
  kTouchBeforeV,         ///< and in v
  kTouchNextQ,           ///< A_vq: the next speed, or by how much it differs, per place [1/s]
  kTouchNextV,           ///< fast: A_vv; slow: A_vv - 1: the same per speed
  kTouchKick,            ///< kick: half the row's move, as the partial's speed takes it
  kTouchJumpLast,        ///< a jump by kick in the tail's a [kg]
  kTouchJumpNext,        ///< and what it adds to kTouchTrace a + kTouchDet b in the small step after it [kg]
  kTouchEnd,             ///< w M_n / T: the push on the row per speed that the partial gains [kg/s]
  kTouchAt               ///< w_p, the partial's weight at place p: kTouchAt + p, as many as there are places
};

/// Lanes of a sum over the partials in the head.
inline constexpr int kSumLanes = 2;

/// Doubles in a chunk of a table for `places` places.
[[nodiscard]] constexpr int touch_chunk(int places) noexcept { return (kTouchAt + places) * kBlockLanes; }

// ===========================================================================================================
// The tables' maker
// ===========================================================================================================

/// Rows of numbers that follow each other in time. Before each row stand kLead zeros: what has not happened
/// yet. So a short sum may take eight results at once and read there what lies in the future of the first of
/// them.
struct TimeRows {
  /// The zeros before a row's first number.
  static constexpr std::size_t kLead = 8;
  std::span<double> data;  ///< the rows with their zeros, one after the other
  std::size_t stride = 0;  ///< from one row's first number to the next one's: kLead + the row's length

  /// Doubles that `rows` rows of `length` numbers take.
  static constexpr std::size_t size(int rows, int length) noexcept {
    return static_cast<std::size_t>(rows) * (kLead + static_cast<std::size_t>(length));
  }
  /// The first number of row n.
  [[nodiscard]] double* row(int n) const noexcept BDSM_NONBLOCKING {
    return data.data() + static_cast<std::size_t>(n) * stride + kLead;
  }
};

/// What the short sums are made of (the overview's three rows of answers, and the free string's).
struct TouchSums {
  TimeRows heard;   ///< heard_pq(r), r < F: a row for each pair p <= q (touch_pair); the same both ways
  TimeRows moved;   ///< moved_p(r), r < F: a row for each place
  TimeRows pushed;  ///< pushed_pj(r), r < B: a row for each small step j of each place, row p K + j
  std::span<double> free;  ///< h(r), r < B: the push r samples after a unit move of the row if nothing acts
};

/// A string, and the places at which something acts on it.
struct TouchSource {
  const BlockSource* partials = nullptr;  ///< the partials, the string's place in the sample
  int places = 0;                         ///< 1 to kMaxTouchPlaces
  std::array<std::span<const double>, kMaxTouchPlaces> weight{};  ///< per place: w_p of every partial
  /// Per place: its lever psi_pj in each small step of a sample.
  std::array<std::array<double, kMaxTouchSteps>, kMaxTouchPlaces> lever{};
};

/// Where the pair p <= q lies in TouchSums::heard.
[[nodiscard]] constexpr int touch_pair(int p, int q) noexcept BDSM_NONBLOCKING { return q * (q + 1) / 2 + p; }

/// Fills a table's coefficient columns (all but place and speed) and the short sums' rows from `source`, in
/// 32 digits, each number rounded once. Returns how many of the chunks go by differences. Plan time;
/// allocates nothing. table and the rows' leads must be zero where nothing is written.
template <int B>
int make_touch_tables(const TouchSource& source, std::span<double> table, const TouchSums& sums) noexcept;

// ===========================================================================================================
// The short sums
// ===========================================================================================================

/// Results that a short sum forms at once.
inline constexpr int kSumBlock = 8;

// Which row a short sum reads for place p and source q: four small types, of which it takes one.

/// Of a table that is the same both ways, with one row for each pair of places (touch_pair).
struct RowByPair {
  /// The row of p and q.
  static constexpr int of(int p, int q) noexcept BDSM_NONBLOCKING {
    return p < q ? touch_pair(p, q) : touch_pair(q, p);
  }
};
/// Of a table with a row for each place and each of Q sources, place by place.
template <int Q>
struct RowBySquare {
  /// The row of p and q.
  static constexpr int of(int p, int q) noexcept BDSM_NONBLOCKING { return p * Q + q; }
};
/// Of one with a row for each place, for the one source that there is.
struct RowByPlace {
  /// The row of p.
  static constexpr int of(int p, int /*q*/) noexcept BDSM_NONBLOCKING { return p; }
};
/// Of one with a row for each source, for the one place.
struct RowBySource {
  /// The row of q.
  static constexpr int of(int /*p*/, int q) noexcept BDSM_NONBLOCKING { return q; }
};

/// What the inputs so far have caused: out_p[i] = sum_k sum_q a_pq[i - shift - lag k] in_q[k step] for the
/// results i in [from, to) at P places, over the first `inputs` inputs of Q sources.
///
/// a_pq is row Row::of(p, q) of `answers`; a row that stands for two pairs is fetched once. in: Q rows,
/// in_stride apart; out: P rows, out_stride apart, overwritten. from and to are multiples of kSumBlock. Input
/// k acts from i = shift + lag k on; for earlier results the row's leading zeros are read.
///
/// Each result keeps one running sum per source, so that a processor need not wait for one product before it
/// begins the next; the order of the additions is the same at every vector width. Audio thread.
template <int P, int Q, class Row, int W = simd::chunk_width<double, kSumBlock>()>
void short_sums(const TimeRows& answers, int shift, int lag, const double* BDSM_RESTRICT in,
                std::size_t in_stride, int step, int inputs, double* BDSM_RESTRICT out,
                std::size_t out_stride, int from, int to) noexcept BDSM_NONBLOCKING {
  using V = simd::vec<double, W>;
  constexpr int J = kSumBlock / W;
  const auto at_row = [](int n, std::size_t stride) noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(n) * stride;
  };
  for (int at = from; at < to; at += kSumBlock) {
    // 1. The inputs that act on one of the eight results at least, one after the other.
    const int last = at + kSumBlock - 1 - shift;
    const int count = last < 0 ? 0 : (last / lag + 1 < inputs ? last / lag + 1 : inputs);
    V sum[P][Q][J];
    BDSM_SIMD_UNROLL
    for (int n = 0; n < P * Q * J; ++n) sum[n / (Q * J)][n / J % Q][n % J] = V::zero();
    for (int k = 0; k < count; ++k) {
      V x[Q];
      BDSM_SIMD_UNROLL
      for (int q = 0; q < Q; ++q)
        x[q] = V::broadcast(in[at_row(q, in_stride) + static_cast<std::size_t>(k * step)]);
      const std::ptrdiff_t r = at - shift - static_cast<std::ptrdiff_t>(lag) * k;
      BDSM_SIMD_UNROLL
      for (int j = 0; j < J; ++j) {
        BDSM_SIMD_UNROLL
        for (int n = 0; n < P * Q; ++n) {  // place n / Q, source n % Q
          V& y = sum[n / Q][n % Q][j];
          y = simd::fmadd(V::load(answers.row(Row::of(n / Q, n % Q)) + r + j * W), x[n % Q], y);
        }
      }
    }
    // 2. Over the sources.
    BDSM_SIMD_UNROLL
    for (int n = 0; n < P * J; ++n) {  // place n / J, vector n % J
      V all = sum[n / J][0][n % J];
      BDSM_SIMD_UNROLL
      for (int q = 1; q < Q; ++q) all = simd::add(all, sum[n / J][q][n % J]);
      simd::store(out + at_row(n / J, out_stride) + at + n % J * W, all);
    }
  }
}

// ===========================================================================================================
// The passes over the partials
// ===========================================================================================================

namespace detail {

/// The head of `chunks` chunks of one kind (Slow: by differences) from c on, each `size` doubles long.
/// flows [(F + 1) P kSumLanes]: each place's speed at every small step's edge, step by step, in the lanes of
/// a sum; gains [B kSumLanes]: the push on the row in every sample. Both are added to. Returns where the next
/// chunk begins.
template <int B, int P, bool Slow, int W>
BDSM_ALWAYS_INLINE const double* touch_head_chunks(const double* BDSM_RESTRICT c, int size, int chunks,
                                                   int steps, double* BDSM_RESTRICT flows,
                                                   double* BDSM_RESTRICT gains) noexcept BDSM_NONBLOCKING {
  using V = simd::vec<double, W>;
  constexpr int J = kBlockLanes / W;
  // sum += weight x: partial n into lane n mod kSumLanes, one after the other.
  const auto add = [](double* sum, const V(&weight)[J], const V(&x)[J]) noexcept BDSM_NONBLOCKING {
    constexpr int kParts = kSumLanes / W;
    BDSM_SIMD_UNROLL
    for (int part = 0; part < kParts; ++part) {
      V y = V::load(sum + part * W);
      BDSM_SIMD_UNROLL
      for (int j = part; j < J; j += kParts) y = simd::fmadd(weight[j], x[j], y);
      simd::store(sum + part * W, y);
    }
  };
  for (int k = 0; k < chunks; ++k, c += size) {
    const auto column = [c](int which, int j) noexcept BDSM_NONBLOCKING {
      return V::load(lanes<W>(c, which, j));
    };
    // a is the speed at the small step's start, b the next one (fast) or by how much it will differ (slow).
    V t[J], p[J], a[J], b[J], end[J], at[P][J];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      t[j] = column(kTouchTrace, j);
      p[j] = column(kTouchDet, j);
      end[j] = column(kTouchEnd, j);
      BDSM_SIMD_UNROLL
      for (int q = 0; q < P; ++q) at[q][j] = column(kTouchAt + q, j);
      a[j] = column(kSpeed, j);
      b[j] = simd::fmadd(column(kTouchNextV, j), a[j], simd::mul(column(kTouchNextQ, j), column(kPlace, j)));
    }
    double* f = flows;
    for (int m = 0; m < B; ++m) {
      V gain[J];  // fast: the speed at the sample's start; slow: what it has gained since
      BDSM_SIMD_UNROLL
      for (int j = 0; j < J; ++j) gain[j] = Slow ? V::zero() : a[j];
      for (int i = 0; i < steps; ++i, f += P * kSumLanes) {
        BDSM_SIMD_UNROLL
        for (int q = 0; q < P; ++q) add(f + q * kSumLanes, at[q], a);
        BDSM_SIMD_UNROLL
        for (int j = 0; j < J; ++j) {
          if constexpr (Slow) {
            gain[j] = simd::add(gain[j], b[j]);
            a[j] = simd::add(a[j], b[j]);
            b[j] = simd::fmadd(t[j], a[j], simd::mul(p[j], b[j]));
          } else {
            const V next = simd::fmadd(t[j], b[j], simd::mul(p[j], a[j]));
            a[j] = b[j];
            b[j] = next;
          }
        }
      }
      if constexpr (!Slow) {
        BDSM_SIMD_UNROLL
        for (int j = 0; j < J; ++j) gain[j] = simd::sub(a[j], gain[j]);
      }
      add(gains + m * kSumLanes, end, gain);
    }
    BDSM_SIMD_UNROLL
    for (int q = 0; q < P; ++q) add(f + q * kSumLanes, at[q], a);
  }
  return c;
}

/// The tail of `chunks` chunks of one kind from c on, each `size` doubles long: `pushes` [P rows of `stride`]
/// in every small step, `moves` [B] of the row in every sample. Returns where the next chunk begins.
template <int B, int P, bool Slow, int W>
BDSM_ALWAYS_INLINE double* touch_tail_chunks(double* BDSM_RESTRICT c, int size, int chunks, int steps,
                                             const double* BDSM_RESTRICT moves,
                                             const double* BDSM_RESTRICT pushes,
                                             std::size_t stride) noexcept BDSM_NONBLOCKING {
  using V = simd::vec<double, W>;
  constexpr int J = kBlockLanes / W;
  for (int k = 0; k < chunks; ++k, c += size) {
    const auto column = [c](int which, int j) noexcept BDSM_NONBLOCKING {
      return V::load(lanes<W>(c, which, j));
    };
    V t[J], p[J], a[J], b[J], last[J], next[J], at[P][J];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      t[j] = column(kTouchTrace, j);
      p[j] = column(kTouchDet, j);
      last[j] = column(kTouchJumpLast, j);
      next[j] = column(kTouchJumpNext, j);
      BDSM_SIMD_UNROLL
      for (int q = 0; q < P; ++q) at[q][j] = column(kTouchAt + q, j);
      a[j] = V::zero();
      b[j] = V::zero();
    }
    // What the P places push into the partials of vector j in small step e.
    const auto pushed = [&at](int j, const V(&push)[P]) noexcept BDSM_NONBLOCKING {
      V in = simd::mul(at[0][j], push[0]);
      BDSM_SIMD_UNROLL
      for (int q = 1; q < P; ++q) in = simd::fmadd(at[q][j], push[q], in);
      return in;
    };
    // 1. The running numbers through the block, small step by small step. The first one of every sample
    //    begins with the jump between two samples, but for the block's first sample.
    const double* e = pushes;
    for (int m = 0; m < B; ++m) {
      const V jump = V::broadcast(m > 0 ? moves[m - 1] + moves[m] : 0.0);
      for (int i = 0; i < steps; ++i, ++e) {
        V push[P];
        BDSM_SIMD_UNROLL
        for (int q = 0; q < P; ++q) push[q] = V::broadcast(e[static_cast<std::size_t>(q) * stride]);
        if (i == 0) {
          BDSM_SIMD_UNROLL
          for (int j = 0; j < J; ++j) {
            const V in = simd::fmadd(next[j], jump, pushed(j, push));
            const V now = simd::fmadd(t[j], a[j], simd::fmadd(p[j], b[j], in));
            const V was = simd::fmadd(last[j], jump, a[j]);
            a[j] = Slow ? simd::add(was, now) : now;
            b[j] = Slow ? now : was;
          }
        } else {
          BDSM_SIMD_UNROLL
          for (int j = 0; j < J; ++j)
            turn<Slow>(simd::fmadd(t[j], a[j], simd::fmadd(p[j], b[j], pushed(j, push))), a[j], b[j]);
        }
      }
    }
    // 2. The state at the block's end, the smallest terms first, and the two half jumps at its edges.
    const V first_move = V::broadcast(moves[0]);
    const V last_move = V::broadcast(moves[B - 1]);
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const V kick = column(kTouchKick, j);
      const V q = column(kPlace, j);
      const V v = simd::fmadd(kick, first_move, column(kSpeed, j));
      const auto end = [&](int of_last, int of_before, int rest_q, int rest_v, int map_q,
                           int map_v) noexcept BDSM_NONBLOCKING {
        V x = simd::fmadd(column(of_before, j), b[j], simd::mul(column(of_last, j), a[j]));
        x = simd::fmadd(column(rest_q, j), q, x);
        x = simd::fmadd(column(rest_v, j), v, x);
        x = simd::fmadd(column(map_v, j), v, x);
        return simd::fmadd(column(map_q, j), q, x);
      };
      const V q1 = end(kTouchLastQ, kTouchBeforeQ, kTouchRestQQ, kTouchRestQV, kTouchMapQQ, kTouchMapQV);
      const V v1 = end(kTouchLastV, kTouchBeforeV, kTouchRestVQ, kTouchRestVV, kTouchMapVQ, kTouchMapVV);
      simd::store(lanes<W>(c, kPlace, j), q1);
      simd::store(lanes<W>(c, kSpeed, j), simd::fmadd(kick, last_move, v1));
    }
  }
  return c;
}

}  // namespace detail

/// A touched string's tail: the pushes at its P places and the row's moves of the block that ends taken into
/// the state.
///
/// table: `chunks` chunks of columns (TouchColumn), the first `slow` of them by differences; steps: K, 1 to
/// kMaxTouchSteps; moves [B]: the changes of the row's speed [m/s]; pushes: P rows of K B [N], `stride`
/// doubles apart. `places`: how many the table was made for, P at least; the pass takes its first P, and the
/// others must have no push in this block. Out of line, as block_tail. Audio thread; one thread at a time per
/// table.
template <int B, int P, int W = simd::chunk_width<double, kBlockLanes>()>
BDSM_NOINLINE void touch_tail(double* BDSM_RESTRICT table, int chunks, int slow, int steps,
                              const double* BDSM_RESTRICT moves, const double* BDSM_RESTRICT pushes,
                              std::size_t stride, int places = P) noexcept BDSM_NONBLOCKING {
  static_assert(block_size_ok(B), "a block is a control tick, a half or a quarter of one");
  static_assert(P >= 1 && P <= kMaxTouchPlaces);
  const int size = touch_chunk(places);
  double* rest = detail::touch_tail_chunks<B, P, true, W>(table, size, slow, steps, moves, pushes, stride);
  detail::touch_tail_chunks<B, P, false, W>(rest, size, chunks - slow, steps, moves, pushes, stride);
}

/// A touched string's head: what its P places hear and what it pushes on its row in the block to come, if
/// nothing acts on it and the row's speed stays.
///
/// flows: P rows of K B + 1, `stride` doubles apart, each place's speed as seen from the string's end at the
/// small steps' edges [m/s], overwritten; pushes [B]: added to [N]. The table and `places` as for touch_tail;
/// the state is only read. Audio thread.
template <int B, int P, int W = simd::chunk_width<double, kSumLanes>()>
BDSM_NOINLINE void touch_head(const double* BDSM_RESTRICT table, int chunks, int slow, int steps,
                              double* BDSM_RESTRICT flows, std::size_t stride, double* BDSM_RESTRICT pushes,
                              int places = P) noexcept BDSM_NONBLOCKING {
  static_assert(block_size_ok(B), "a block is a control tick, a half or a quarter of one");
  static_assert(P >= 1 && P <= kMaxTouchPlaces);
  static_assert(W <= kSumLanes);
  // 1. The sums in lanes, for the small steps that there are.
  alignas(kCacheLine) double flow[(B * kMaxTouchSteps + 1) * P * kSumLanes];
  alignas(kCacheLine) double gain[B * kSumLanes] = {};
  const int edges = B * steps + 1;
  for (int i = 0; i < edges * P * kSumLanes; ++i) flow[i] = 0.0;
  const int size = touch_chunk(places);
  const double* rest = detail::touch_head_chunks<B, P, true, W>(table, size, slow, steps, flow, gain);
  detail::touch_head_chunks<B, P, false, W>(rest, size, chunks - slow, steps, flow, gain);
  // 2. Over the lanes.
  for (int i = 0; i < edges; ++i)
    for (int q = 0; q < P; ++q) {
      const double* x = flow + (i * P + q) * kSumLanes;
      flows[static_cast<std::size_t>(q) * stride + static_cast<std::size_t>(i)] = x[0] + x[1];
    }
  for (int m = 0; m < B; ++m) pushes[m] += gain[m * kSumLanes] + gain[m * kSumLanes + 1];
}

}  // namespace bdsm
