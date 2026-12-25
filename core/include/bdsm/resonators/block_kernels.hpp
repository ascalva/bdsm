#pragma once
// -- Resonators / block kernels: a free string's partials, B samples in one visit ---------------------------
// OBJECT:    the loops over a string's partials when nothing touches the string for a block of B samples:
//            the head (what the string will push on the bridge in each of them, if the bridge moves on
//            evenly), the tail (the bridge's B moves taken into every partial's place and speed) and both in
//            one pass; the columns of the table they read; and block_answer, the short sum that joins the
//            two.
// INVARIANT: head, tail and short sums together are the string's step taken B times, exactly in exact
//            arithmetic; every sum has one order, written in the source (partials in chunks of eight, joined
//            by simd::reduce_tree, the chunks one after the other), so a build gives the same bits at every
//            vector width, and whether tail and head run apart or as one; a table's inert places (all zero)
//            add nothing; the kernels never allocate, lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_block_strings.cpp ("a block is the string's own step taken B times", against the step
// in
//            32 digits; "the kernels at width 1 give the same bits", "tail and head apart or in one pass");
//            static: the static_asserts on B, and BDSM_NONBLOCKING, by -Werror=function-effects in the tests
//            wherever the compiler has it.
// SEE:       ADR-0017 3.1, A.1 (the three parts of a block and their formulas) and A.3 (the rounding);
//            block_tables.hpp (BlockString: the table, where its numbers come from, the string's energy);
//            mode_kernels.hpp (the same partials one sample at a time); simd/simd.hpp (the vectors and their
//            bits).
//
// Why blocks. The piano has some 19,000 partials, and one sample costs each of them a dozen operations. That
// is little work, but the numbers do not fit into the processor's nearest memory, so a core that takes one
// sample at a time spends most of it on fetching them, 48,000 times a second. Here a partial is fetched once
// and moved B samples ahead before the next one is looked at.
//
// Why that is allowed. A free string feels nothing but its end on the bridge. Let x = (q, v) be a partial's
// place and speed as seen from that end. In one sample
//
//   x+ = A x + b d            d the change of the end's speed in the sample
//   y  = g x                  its share of the string's push on the bridge in the sample
//
// (block_tables.hpp says what A, b and g are). The string does not know d before the bridge is solved, and
// the bridge needs y to be solved. But the equations are linear, so what is known splits from what is not:
//
//   y(m) = g A^m x(0)  +  sum_{l < m} g A^(m-1-l) b d(l)
//          -- head --     ---- the string's answers to the moves of this block so far ----
//
// The head needs only the state at the block's start: every partial runs B samples ahead by itself. The
// second term, summed over the partials, needs one number per distance, h(r) = sum_n g A^(r-1) b, worked out
// once and for all. So a block runs like this:
//
//   head            y0(m) for m = 0 .. B - 1, summed over the partials               this file
//   sample by       y(m) = y0(m) + sum_{l < m} h(m - l) d(l)     (block_answer)      whoever solves the
//   bridge sample          the bridge is solved with it, which gives d(m) tail            x(B) from x(0) and
//   the d(m) of the block                         this file
//
// Nothing is late: the bridge has the string's push in the very sample, as when both go one by one.
//
// The head's recursion. A 2 x 2 map satisfies its own characteristic equation, A^2 = t A - p, with t its
// trace and p its determinant. So a partial's push z(m) = g A^m x(0) obeys
//
//   z(m+1) = t z(m) - p z(m-1)
//
// from z(0) = g x and z(1) = (g A) x on: two multiplications a sample, and the state itself is not needed.
//
// The tail's recursion. The same equation gives A^k = u_(k+1) + u_k (A - t), where u_k = t u_(k-1) - p
// u_(k-2) with u_0 = 0 and u_1 = 1. Put into the sum over the moves, it leaves one running number per
// partial:
//
//   s(m) = d(m) + t s(m-1) - p s(m-2)
//   x(B) = A^B x(0) + b s(B-1) + (A - t) b s(B-2)
//
// Slow partials go by differences. A partial that turns by a small angle in a sample has t close to 2, and
// t z(m) - p z(m-1) subtracts two nearly equal numbers. With the difference u(m) = z(m) - z(m-1) carried
// along, the same recursion reads
//
//   u(m+1) = p u(m) - e z(m),   z(m+1) = z(m) + u(m+1),   e = 1 + p - t
//
// and e, which is small, is worked out exactly before it is rounded. The tail's s goes the same way. The
// first `slow` chunks of a table are of this kind: their columns hold what fits it (BlockColumn).
//
//   kind       column kTrace   column kDet   a          b                start of the head's a, b
//   fast       t               -p            z(m)       z(m-1)           (g A) x,  g x
//   slow       -e              p             z(m)       z(m) - z(m-1)    g x + b,  (g (A - 1)) x
//   both       new = kTrace a + kDet b (+ d(m) in the tail); then fast: b = a, a = new; slow: b = new, a = a
//   + new
//
// So both kinds are the same two multiplications, and the slow one an addition more.
//
// The map over the block. A^B would be applied again and again, 3,000 times a second, and its rounding would
// push the string the same way each time. So each of its entries is kept as a sum of two doubles, and the
// small halves are added first.
//
// Lanes. Partials go in chunks of kBlockLanes = 8, held as J vectors of W; a chunk's columns lie together,
// 1,280 bytes, so a visit reads memory in a straight line. A chunk's eight pushes are joined by
// simd::reduce_tree and added to the sample's sum, chunk after chunk. The slow chunks are taken two at a time
// where there are two: each step of their recursion waits longer for the one before, and a second chunk fills
// the wait. The order of the sum is the same either way.
//
// Not here: the table's numbers and the state's meaning (block_tables.hpp); the bridge; strings with a damper
// or a hammer on them (ADR-0017 A.2), which have unknowns of their own inside a block.

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// The table: columns of a chunk
// ===========================================================================================================

/// Partials in a chunk of a block table: its lanes.
inline constexpr int kBlockLanes = 8;

/// The columns of a chunk, kBlockLanes doubles each, in the order in which they lie. d is the row's change of
/// speed in a sample; the overview has the formulas, and what "slow" columns hold instead.
enum BlockColumn : int {
  kPlace,        ///< q, the partial's place at the block's start [m]
  kSpeed,        ///< v, its speed there, as seen from the string's end [m/s]
  kTrace,        ///< fast: t, the trace of the sample's map A; slow: -e = t - 1 - p
  kDet,          ///< fast: -p, minus its determinant; slow: p
  kMapQQ,        ///< (A^B)_qq, rounded
  kMapQV,        ///< (A^B)_qv [s]
  kMapVQ,        ///< (A^B)_vq [1/s]
  kMapVV,        ///< (A^B)_vv
  kRestQQ,       ///< what the rounding of (A^B)_qq lost; the next three likewise
  kRestQV,       ///< of (A^B)_qv
  kRestVQ,       ///< of (A^B)_vq
  kRestVV,       ///< of (A^B)_vv
  kLastQ,        ///< what the tail's a leaves in q: fast b_q; slow b_q + c_q, with c = (A - t) b [s]
  kLastV,        ///< and in v
  kBeforeQ,      ///< what the tail's b leaves in q: fast c_q; slow -c_q [s]
  kBeforeV,      ///< and in v
  kPushQ,        ///< g_q, the push per place [N/m]
  kPushV,        ///< g_v, the push per speed [kg/s]
  kNextQ,        ///< fast: (g A)_q, the next sample's push; slow: (g (A - 1))_q, by how much it differs [N/m]
  kNextV,        ///< the same per speed [kg/s]
  kBlockColumns  ///< how many there are
};

/// Doubles in a chunk of a table.
inline constexpr int kBlockChunk = static_cast<int>(kBlockColumns) * kBlockLanes;

// ===========================================================================================================
// The passes over the partials
// ===========================================================================================================

namespace detail {

/// `chunks` chunks of one kind (Slow: by differences), G at a time (chunks a multiple of G), from c on: the
/// tail with the block's moves, then the head into sums. Returns where the next chunk begins.
///
/// W lanes a vector; the arrays below are indexed by unrolled counters only, so they stay in registers.
template <int B, bool Tail, bool Head, bool Slow, int G, int W>
BDSM_ALWAYS_INLINE double* block_chunks(double* BDSM_RESTRICT c, int chunks,
                                        const double* BDSM_RESTRICT moves,
                                        double* BDSM_RESTRICT sums) noexcept BDSM_NONBLOCKING {
  using V = simd::vec<double, W>;
  constexpr int J = kBlockLanes / W;  // the vectors of one chunk
  constexpr int Q = G * J;            // the vectors at work side by side
  for (int k = 0; k < chunks; k += G, c += G * kBlockChunk) {
    // Vector j of a column: the first J belong to the first chunk of the G, the next J to the second.
    const auto at = [c](int column, int j) noexcept BDSM_NONBLOCKING {
      return c + (j / J) * kBlockChunk + column * kBlockLanes + (j % J) * W;
    };
    // One sample of the recursion (the overview's last line): `in` is the tail's move, or nothing in the
    // head.
    const auto turn = [](V next, V& a, V& b) noexcept BDSM_NONBLOCKING {
      if constexpr (Slow) {
        b = next;
        a = simd::add(a, b);
      } else {
        b = a;
        a = next;
      }
    };
    // The chunk's part of sample m's push. Chunk by chunk, so that G changes nothing in the sum.
    const auto collect = [&](int m, const V(&z)[Q]) noexcept BDSM_NONBLOCKING {
      BDSM_SIMD_UNROLL
      for (int g = 0; g < G; ++g) {
        V part[J];
        BDSM_SIMD_UNROLL
        for (int j = 0; j < J; ++j) part[j] = z[g * J + j];
        sums[m] += simd::reduce_tree(part);
      }
    };

    V t[Q], p[Q], q[Q], v[Q], a[Q], b[Q];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < Q; ++j) {
      t[j] = V::load(at(kTrace, j));
      p[j] = V::load(at(kDet, j));
      q[j] = V::load(at(kPlace, j));
      v[j] = V::load(at(kSpeed, j));
    }

    if constexpr (Tail) {
      // s(0) = d(0); before it there was nothing.
      BDSM_SIMD_UNROLL
      for (int j = 0; j < Q; ++j) {
        a[j] = V::broadcast(moves[0]);
        b[j] = Slow ? a[j] : V::zero();
      }
      BDSM_SIMD_UNROLL
      for (int m = 1; m < B; ++m) {
        const V d = V::broadcast(moves[m]);
        BDSM_SIMD_UNROLL
        for (int j = 0; j < Q; ++j) turn(simd::fmadd(t[j], a[j], simd::fmadd(p[j], b[j], d)), a[j], b[j]);
      }
      // The state at the block's end, the smallest terms first: the moves' share, the map's low halves, the
      // map.
      BDSM_SIMD_UNROLL
      for (int j = 0; j < Q; ++j) {
        const auto over = [&](int last, int before, int rest_q, int rest_v, int map_q,
                              int map_v) noexcept BDSM_NONBLOCKING {
          V x = simd::fmadd(V::load(at(before, j)), b[j], simd::mul(V::load(at(last, j)), a[j]));
          x = simd::fmadd(V::load(at(rest_q, j)), q[j], x);
          x = simd::fmadd(V::load(at(rest_v, j)), v[j], x);
          x = simd::fmadd(V::load(at(map_v, j)), v[j], x);
          return simd::fmadd(V::load(at(map_q, j)), q[j], x);
        };
        const V q1 = over(kLastQ, kBeforeQ, kRestQQ, kRestQV, kMapQQ, kMapQV);
        const V v1 = over(kLastV, kBeforeV, kRestVQ, kRestVV, kMapVQ, kMapVV);
        q[j] = q1;
        v[j] = v1;
        simd::store(at(kPlace, j), q1);
        simd::store(at(kSpeed, j), v1);
      }
    }

    if constexpr (Head) {
      // The first two pushes come from the state; from then on each from the two before it.
      BDSM_SIMD_UNROLL
      for (int j = 0; j < Q; ++j)
        a[j] = simd::fmadd(V::load(at(kPushV, j)), v[j], simd::mul(V::load(at(kPushQ, j)), q[j]));
      collect(0, a);
      BDSM_SIMD_UNROLL
      for (int j = 0; j < Q; ++j)
        turn(simd::fmadd(V::load(at(kNextV, j)), v[j], simd::mul(V::load(at(kNextQ, j)), q[j])), a[j], b[j]);
      collect(1, a);
      BDSM_SIMD_UNROLL
      for (int m = 2; m < B; ++m) {
        BDSM_SIMD_UNROLL
        for (int j = 0; j < Q; ++j) turn(simd::fmadd(t[j], a[j], simd::mul(p[j], b[j])), a[j], b[j]);
        collect(m, a);
      }
    }
  }
  return c;
}

}  // namespace detail

/// A string's visit between two blocks: the tail of the one that ends (Tail: the row's B moves [m/s] taken
/// into the state) and the head of the next (Head: what the string will push on its row in each of the B
/// samples to come if the row's speed stays as it is, added to pushes [N]).
///
/// table: `chunks` chunks of columns (BlockColumn), the first `slow` of them by differences; 64-byte aligned.
/// moves is read only with Tail, pushes only with Head. One function per combination, out of line: a string
/// is a few microseconds of work, a call nothing beside it. W is the vector width (a test asks for 1). Audio
/// thread; one thread at a time per table.
template <int B, bool Tail, bool Head, int W = simd::chunk_width<double, kBlockLanes>()>
BDSM_NOINLINE void block_pass(double* BDSM_RESTRICT table, int chunks, int slow,
                              const double* BDSM_RESTRICT moves,
                              double* BDSM_RESTRICT pushes) noexcept BDSM_NONBLOCKING {
  static_assert(B == 8 || B == 16, "a block is half a control tick or a quarter of one");
  static_assert(Tail || Head, "a visit does something");
  double sums[B] = {};
  const int pairs = slow - slow % 2;
  double* c = detail::block_chunks<B, Tail, Head, true, 2, W>(table, pairs, moves, sums);
  c = detail::block_chunks<B, Tail, Head, true, 1, W>(c, slow - pairs, moves, sums);
  detail::block_chunks<B, Tail, Head, false, 1, W>(c, chunks - slow, moves, sums);
  if constexpr (Head)
    for (int m = 0; m < B; ++m) pushes[m] += sums[m];
}

/// What the row's moves of this block so far have caused in the string by sample m: sum_{l < m} h(m - l) d(l)
/// [N], to be added to the head's push of that sample. answers[r] is h(r) for r = 1 .. B - 1 (BlockString),
/// or the sum over the strings that share the row. Oldest move first. Audio thread.
inline double block_answer(const double* BDSM_RESTRICT answers, const double* BDSM_RESTRICT moves,
                           int m) noexcept BDSM_NONBLOCKING {
  double y = 0.0;
  for (int l = 0; l < m; ++l) y = fmadd(answers[m - l], moves[l], y);
  return y;
}

}  // namespace bdsm
