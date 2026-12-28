#pragma once
// -- Resonators / block kernels: a free string's partials, B samples in one visit -----------------------
// OBJECT:    the loops over a string's partials when nothing touches the string for a block of B samples:
//            the head (what the string will push on the bridge in each of them, if the bridge moves on
//            evenly) and the tail (the bridge's B moves taken into every partial's place and speed); the
//            columns of the table they read; and block_answer, the short sum that joins the two.
// INVARIANT: head, short sums and tail together are the string's step taken B times, exactly in exact
//            arithmetic; every sum has one order, written in the source (partials in chunks of eight,
//            joined by simd::reduce_tree, the chunks one after the other), so a build gives the same bits
//            at every vector width; a table's inert places (all zero) add nothing; the kernels never
//            allocate, lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_block_strings.cpp ("a block is the string's own step taken B times", against the
//            step in 32 digits; "nearer to the exact step than the engine's string", for the rounding; "the
//            same bits at width 1"); static: the static_asserts on B, and BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0017 3.1, A.1 (the three parts of a block and their formulas) and A.3 (the rounding);
//            block_tables.hpp (BlockString: the table, where its numbers come from, the string's energy);
//            mode_kernels.hpp (the same partials one sample at a time); simd/simd.hpp (the vectors and
//            their bits); simd/exact.hpp (sums and products with what their rounding took away).
//
// Why blocks. The piano has some 20,000 partials, and one sample costs each of them a dozen operations.
// That is little work, but the numbers do not fit into the processor's nearest memory, so a core that takes
// one sample at a time spends most of it on fetching them, 48,000 times a second. Here a partial is fetched
// once and moved B samples ahead before the next string is looked at.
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
//          -- head --     -- the string's answers to the moves of this block so far --
//
// The head needs only the state at the block's start: every partial runs B samples ahead by itself. The
// second term, summed over the partials, needs one number per distance, h(r) = sum_n g A^(r-1) b, worked
// out once and for all. So a block runs like this:
//
//   head          y0(m) for m = 0 .. B - 1, summed over the partials             this file
//   sample by     y(m) = y0(m) + sum_{l < m} h(m - l) d(l)  (block_answer),      whoever solves the
//   sample        then the bridge, which gives d(m)                              bridge
//   tail          x(B) from x(0) and the block's d(m)                            this file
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
// The tail's recursion. The same equation gives A^k = u_(k+1) + u_k (A - t), where u_0 = 0, u_1 = 1 and
// u_k = t u_(k-1) - p u_(k-2). Put into the sum over the moves, it leaves one running number per partial:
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
//   kind    column kTrace    column kDet    a       b                start of the head's a and b
//   fast    t                -p             z(m)    z(m-1)           (g A) x        and  g x
//   slow    -e               p              z(m)    z(m) - z(m-1)    g x + b        and  (g (A - 1)) x
//
// Both kinds form the same next = kTrace a + kDet b (in the tail + d(m)). A fast partial then has b = a and
// a = next, a slow one b = next and a = a + next: an addition more.
//
// The map over the block. A^B is applied again and again, 1,500 to 6,000 times a second, and its rounding
// would push the string the same way each time. So each of its entries is kept as a sum of two doubles, and
// both take part in every block (map_row below: how the small one gets through the rounding of the large
// one).
//
// Lanes. Partials go in chunks of kBlockLanes = 8, held as J vectors of W; a chunk's columns lie together,
// 1,280 bytes, so a visit reads memory in a straight line. A chunk's eight pushes are joined by
// simd::reduce_tree and added to the sample's sum, chunk after chunk.
//
// Tail and head are two loops over the string, although one could do both: a partial's head cannot begin
// before its tail has ended, and a processor would wait at each chunk for that. One loop after the other it
// finds the next chunk's work to do meanwhile (a tenth of the time, measured), and a string's table, 16 kB
// for a hundred partials, stays in the nearest memory between the two.
//
// Not here: the table's numbers and the state's meaning (block_tables.hpp); the bridge; strings with a
// damper or a hammer on them (ADR-0017 A.2), which have unknowns of their own inside a block.

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/simd/exact.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// The table: columns of a chunk
// ===========================================================================================================

/// Partials in a chunk of a block table: its lanes.
inline constexpr int kBlockLanes = 8;

/// Whether a block may have b samples: a control tick of 32, a half or a quarter of one. The longer the
/// block, the rarer the visits to the partials, and the longer the short sums in between: with a bridge
/// that is solved sample by sample, 8 and 16 cost the same, and 32 a tenth to a fifth more (ADR-0017
/// 3.3). Tables are made for these three (block_tables.hpp).
[[nodiscard]] constexpr bool block_size_ok(int b) noexcept { return b == 8 || b == 16 || b == 32; }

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

/// Where vector j (W lanes) of a column is in the chunk at c.
template <int W, class T>
BDSM_ALWAYS_INLINE T* lanes(T* c, int column, int j) noexcept BDSM_NONBLOCKING {
  return c + column * kBlockLanes + j * W;
}

/// One row of the map over a block and what the moves add: (m + dm) x + (k + dk) y + z, rounded at the
/// result's own size as if at once. m and k are entries of A^B, dm and dk what their rounding lost.
///
/// dm x is less than half of the last digit of m x. A fused multiply-add rounds the exact m x together with
/// what has been summed so far, so the small terms go first and take part. Without one m x is rounded by
/// itself, to a whole number of last digits. A sum of such numbers and something smaller than half a digit is
/// rounded back to them, in every block, and the string would run on the rounded map again. (Only a bridge
/// that stands still lets that happen, since any move in z tips the rounding now one way and now the other.
/// There the error after a second was four times the engine's own in blocks of 16 and nine times in blocks of
/// 8, where 1.1 is allowed.) So there the products' and their sum's rests are found and join the small terms.
template <class V>
BDSM_ALWAYS_INLINE V map_row(V m, V dm, V x, V k, V dk, V y, V z) noexcept BDSM_NONBLOCKING {
  z = simd::fmadd(dk, y, simd::fmadd(dm, x, z));
  if constexpr (kFastFma<double>) {
    return simd::fmadd(m, x, simd::fmadd(k, y, z));
  } else {
    const simd::Exact<V> a = simd::two_product(m, x);
    const simd::Exact<V> b = simd::two_product(k, y);
    const simd::Exact<V> s = simd::two_sum(a.value, b.value);
    return simd::add(s.value, simd::add(z, simd::add(s.rest, simd::add(a.rest, b.rest))));
  }
}
/// (m + dm) x + z likewise: a row with one large entry, and small terms z.
template <class V>
BDSM_ALWAYS_INLINE V map_row(V m, V dm, V x, V z) noexcept BDSM_NONBLOCKING {
  z = simd::fmadd(dm, x, z);
  if constexpr (kFastFma<double>) {
    return simd::fmadd(m, x, z);
  } else {
    const simd::Exact<V> a = simd::two_product(m, x);
    return simd::add(a.value, simd::add(z, a.rest));
  }
}

/// One sample of a partial's recursion, given next = kTrace a + kDet b (+ the tail's move): the overview's
/// table of the two kinds.
template <bool Slow, class V>
BDSM_ALWAYS_INLINE void turn(V next, V& a, V& b) noexcept BDSM_NONBLOCKING {
  if constexpr (Slow) {
    b = next;
    a = simd::add(a, b);
  } else {
    b = a;
    a = next;
  }
}

/// The tail of `chunks` chunks of one kind (Slow: by differences) from c on. Returns where the next chunk
/// begins. The arrays are indexed by unrolled counters only, so they stay in registers.
template <int B, bool Slow, int W>
BDSM_ALWAYS_INLINE double* tail_chunks(double* BDSM_RESTRICT c, int chunks,
                                       const double* BDSM_RESTRICT moves) noexcept BDSM_NONBLOCKING {
  using V = simd::vec<double, W>;
  constexpr int J = kBlockLanes / W;
  for (int k = 0; k < chunks; ++k, c += kBlockChunk) {
    const auto column = [c](int which, int j) noexcept BDSM_NONBLOCKING {
      return V::load(lanes<W>(c, which, j));
    };
    // 1. The running number s through the block. s(0) = d(0); before it there was nothing.
    V t[J], p[J], a[J], b[J];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      t[j] = column(kTrace, j);
      p[j] = column(kDet, j);
      a[j] = V::broadcast(moves[0]);
      b[j] = Slow ? a[j] : V::zero();
    }
    BDSM_SIMD_UNROLL
    for (int m = 1; m < B; ++m) {
      const V d = V::broadcast(moves[m]);
      BDSM_SIMD_UNROLL
      for (int j = 0; j < J; ++j) turn<Slow>(simd::fmadd(t[j], a[j], simd::fmadd(p[j], b[j], d)), a[j], b[j]);
    }
    // 2. The state at the block's end: the map over the block, and what the moves have left.
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const V q = column(kPlace, j);
      const V v = column(kSpeed, j);
      const V moved_q = simd::fmadd(column(kBeforeQ, j), b[j], simd::mul(column(kLastQ, j), a[j]));
      const V moved_v = simd::fmadd(column(kBeforeV, j), b[j], simd::mul(column(kLastV, j), a[j]));
      simd::store(lanes<W>(c, kPlace, j), map_row(column(kMapQQ, j), column(kRestQQ, j), q, column(kMapQV, j),
                                                  column(kRestQV, j), v, moved_q));
      simd::store(lanes<W>(c, kSpeed, j), map_row(column(kMapVQ, j), column(kRestVQ, j), q, column(kMapVV, j),
                                                  column(kRestVV, j), v, moved_v));
    }
  }
  return c;
}

/// The head of `chunks` chunks of one kind (Slow: by differences) from c on, added to sums [N], one for each
/// of the B samples. Returns where the next chunk begins.
template <int B, bool Slow, int W>
BDSM_ALWAYS_INLINE const double* head_chunks(const double* BDSM_RESTRICT c, int chunks,
                                             double* BDSM_RESTRICT sums) noexcept BDSM_NONBLOCKING {
  using V = simd::vec<double, W>;
  constexpr int J = kBlockLanes / W;
  for (int k = 0; k < chunks; ++k, c += kBlockChunk) {
    const auto column = [c](int which, int j) noexcept BDSM_NONBLOCKING {
      return V::load(lanes<W>(c, which, j));
    };
    // The first two pushes come from the state; from then on each from the two before it.
    V t[J], p[J], a[J], b[J];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      t[j] = column(kTrace, j);
      p[j] = column(kDet, j);
      a[j] =
          simd::fmadd(column(kPushV, j), column(kSpeed, j), simd::mul(column(kPushQ, j), column(kPlace, j)));
    }
    sums[0] += simd::reduce_tree(a);
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j)
      turn<Slow>(
          simd::fmadd(column(kNextV, j), column(kSpeed, j), simd::mul(column(kNextQ, j), column(kPlace, j))),
          a[j], b[j]);
    sums[1] += simd::reduce_tree(a);
    BDSM_SIMD_UNROLL
    for (int m = 2; m < B; ++m) {
      BDSM_SIMD_UNROLL
      for (int j = 0; j < J; ++j) turn<Slow>(simd::fmadd(t[j], a[j], simd::mul(p[j], b[j])), a[j], b[j]);
      sums[m] += simd::reduce_tree(a);
    }
  }
  return c;
}

}  // namespace detail

/// A string's tail: the row's B moves of the block that ends [m/s] taken into the state.
///
/// table: `chunks` chunks of columns (BlockColumn), the first `slow` of them by differences; 64-byte aligned.
/// Out of line: a string is some tenths of a microsecond of work, a call a hundredth of that. W is the
/// vector width (a test asks for 1). Audio thread; one thread at a time per table.
template <int B, int W = simd::chunk_width<double, kBlockLanes>()>
BDSM_NOINLINE void block_tail(double* BDSM_RESTRICT table, int chunks, int slow,
                              const double* BDSM_RESTRICT moves) noexcept BDSM_NONBLOCKING {
  static_assert(block_size_ok(B), "a block is a control tick, a half or a quarter of one");
  double* rest = detail::tail_chunks<B, true, W>(table, slow, moves);
  detail::tail_chunks<B, false, W>(rest, chunks - slow, moves);
}

/// A string's head: what it will push on its row in each of the B samples to come, if the row's speed stays
/// as it is, added to pushes [N]. The table as for block_tail; the state is only read. Audio thread.
template <int B, int W = simd::chunk_width<double, kBlockLanes>()>
BDSM_NOINLINE void block_head(const double* BDSM_RESTRICT table, int chunks, int slow,
                              double* BDSM_RESTRICT pushes) noexcept BDSM_NONBLOCKING {
  static_assert(block_size_ok(B), "a block is a control tick, a half or a quarter of one");
  double sums[B] = {};
  const double* rest = detail::head_chunks<B, true, W>(table, slow, sums);
  detail::head_chunks<B, false, W>(rest, chunks - slow, sums);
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
