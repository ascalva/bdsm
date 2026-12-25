#pragma once
// -- Resonators / ModeColumn: a bank's per-mode column, contiguous or in chunks at a stride -----------------
// OBJECT:    a view of one per-mode column of a ModalBank (q, v, dv, ndk, ncq, y0, mass, stiff, diss,
//            or one port's weights): mode n's element, the modes stored in chunks of chunk()
//            consecutive modes, one chunk every chunk_stride() elements; with the accesses a loop
//            reads such columns through (ContiguousModes, AnyModes, RunModes) and column_dot,
//            simd::dot over two of them.
// INVARIANT: mode n lies at data()[(n / chunk) chunk_stride + n % chunk], an element of its own: no
//            two modes share one, and no access reaches the gap between two chunks; the addressing
//            computes no floating-point value, so a value read through it has the bits stored;
//            column_dot(a, b, n) equals simd::dot on the same values bit for bit, a NaN compared as
//            a NaN, whatever the two columns' chunks and strides.
// ENFORCED:  test: test_mode_column.cpp's "ModeColumn addresses mode n at (n / chunk) stride + n %
//            chunk and touches nothing else" (every shape a bank uses and odd ones; offsets() and
//            RunModes at the same elements) and "column_dot is simd::dot bit for bit on strided
//            columns" (every pair of shapes, special values, IEEE subnormals and flush-to-zero,
//            float and double); test_modal_bank.cpp's "a bank on caller storage in blocks runs bit
//            for bit as an arena bank; bad blocks are refused" (kMaxGap and extent() as
//            ModalBank::init(Storage) applies them); test_string_layout.cpp's "the blocked forms give
//            the contiguous forms' bits on segments of every port count and mode count mod 8"
//            (RunModes and column_dot inside a bank); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it (clang 20+).
// SEE:       ADR-0003 6.3 (the block layout and its strided per-string accessors); modal_bank.hpp
//            (with_modes, with_mode_runs, init(Storage), recompute_flows); string_layout.hpp (the
//            blocks); mode_kernels.hpp (the kernels' own addressing: Contig, Blocked);
//            bdsm/simd/simd.hpp (simd::dot, its lanes, and "Bits").
//
// A modal bank keeps each per-mode quantity in a column, one element per mode: the state q and v,
// the coefficients, and one weight column per port (modal_bank.hpp). An arena bank stores every
// column contiguously, mode n at element n. A StringLayout stores many strings' banks in one store,
// in blocks (string_layout.hpp; ADR-0003 6.3): for a segment with P ports, each chunk of L
// consecutive modes (L = 8 for one or two ports, 4 for three or four: the fused kernels' chunk)
// holds the L elements of every column the kernels read side by side, q, v, ndk, ncq, y0 and the P
// weights, so that a pass over a string reads one memory stream. A string bank's column is then
// strided: L modes, then the other columns' chunks, then its next L modes.
//
//   a three-port segment: L = 4 modes per chunk, eight columns, block_stride = 4 (5 + 3) = 32
//
//     block 0    q0 q1 q2 q3 | v0 .. v3 | ndk0 .. ndk3 | ncq0 .. | y0_0 .. | w0_0 .. | w1_0 .. | w2_0 ..
//     block 1    q4 q5 q6 q7 | v4 .. v7 | ...
//
//   q's column: data() = &q0, chunk() = 4, chunk_stride() = 32, so mode 5 is at element 32 + 1 = 33.
//
// The addressing. Mode n of a column whose chunks of `chunk` modes lie chunk_stride elements apart
// is at
//
//   data()[(n / chunk) chunk_stride + n % chunk] = data()[n + (n / chunk) gap],
//   gap = chunk_stride - chunk
//
// The chunk is a power of two, so n / chunk is n >> shift (shift = log2 chunk), and operator[]
// computes n + (n >> shift) gap: a shift, a multiply and an add, on integers. A gap of 0 is a
// contiguous column, mode n at data()[n]: every column of an arena bank, and a layout string's dv,
// mass, stiff and diss. The addressing changes which element is read, never a floating-point value,
// so a loop that reads a strided column computes what it computes on a contiguous copy of it, bit
// for bit, as long as it visits the modes in the same order.
//
// Three accesses. A loop over a bank's modes is written once against an access m, reading mode n of
// column c as m(c, n), and ModalBank::with_modes or with_mode_runs instantiates it with the access
// the bank's columns need:
//   ContiguousModes   mode n at data()[n]: a bank whose every column is contiguous. The loop
//                     compiles to plain array indexing and vectorizes as it did before columns could
//                     be strided.
//   AnyModes          mode n through operator[]: any column, one address computation per element.
//   RunModes          a run of modes at consecutive elements of every column (one chunk of a blocked
//                     bank): the run's first element is found once, and mode n is n - i0 elements
//                     past it, so the loop reads each column from one pointer.
//
// Why the access is chosen once per loop, not per element. Written per access,
// contiguous() ? data()[n] : c[n], the test is folded by the compiler into the strided form, which
// gives the same element when the gap is 0, so a contiguous bank pays the strided arithmetic on
// every access (measured: +7-11% on the sub-stepped keys' loops).
//
// column_dot(a, b, n) is simd::dot over two columns. simd::dot sums a_i b_i on eight lanes: mode i
// on lane i % 8, one multiply-add per mode in mode order, the tail's modes continuing the lanes from
// lane 0, the lanes combined by the fixed pairwise tree ((l0 + l1) + (l2 + l3)) + ((l4 + l5) +
// (l6 + l7)). column_dot makes those operations on those values in that order, so it returns
// simd::dot's bits whatever the strides, a NaN compared as a NaN (where two NaNs meet, which one
// survives, sign and payload, depends on operand order, which a compiler may swap: bdsm/simd/simd.hpp,
// "Bits"). ModalBank::recompute_flows calls it on a layout string's bank where an arena bank calls
// simd::dot, so a bank's cached flows have the same bits in either storage.
//
// Why column_dot reads chunk-wise (decided on 2026-12-13: docs/PROGRESS.md, P5b's question 9; P5b
// is the step of ADR-0003's plan that built the block layout). In the columns a bank holds
// (contiguous, or in chunks of four or eight modes) the eight modes of one lane vector, from a
// multiple of eight, lie as two runs of four consecutive elements, the second offsets()(4) elements
// after the first, and each lane vector offsets()(8) elements after the one before: a chunk of eight
// is one lane vector, two chunks of four make one. So column_dot walks two pointers by constant steps
// and runs simd::dot's vector loop. Reading each mode through operator[] had left that loop scalar,
// part of a 20% slowdown of moving a strike point on layout strings (the benchmark BM_StrikeMove/0).
// A column with a gap whose chunk is one, two, or sixteen or more modes is read mode by mode through
// operator[], in simd::dot's scalar order: the same operations.
//
// Not here: which of a bank's columns are blocked, and the checks of a caller's spans
// (ModalBank::init(Storage), modal_bank.hpp); the blocks themselves (string_layout.hpp); the mode
// kernels' addressing, which takes a column's base pointer and the block stride (mode_kernels.hpp:
// Contig, Blocked); the sub-stepped keys' idle passes, which address a layout string's columns by
// their ModeOffsets (substep_idle.hpp).

#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// ModeColumn and its addressing
// ===========================================================================================================

/// Modes per chunk of a ModeColumn unless it says otherwise. A contiguous column's chunk changes no
/// address (its gap is 0); a blocked one names its own (ModalBank::block_modes: 8 or 4).
inline constexpr std::size_t kModeChunk = 4;

/// A ModeColumn's addressing without its base pointer: (*this)(n) is mode n's offset from the
/// column's data(), in elements. Every block column of a StringLayout string shares one (q, v, ndk,
/// ncq, y0 and the weights have one chunk and one stride), so a pass over several of them computes
/// each mode's offset once and adds it to each base pointer (the sub-stepped keys' idle passes:
/// substep_idle.hpp, from the bank's q column). Integers only; any thread.
struct ModeOffsets {
  std::size_t gap = 0;  ///< chunk_stride - chunk, in elements (0: contiguous)
  unsigned shift = 2;   ///< log2 of the chunk
  /// Mode n's offset: n + (n >> shift) gap, the element operator[] reads.
  [[nodiscard]] constexpr std::size_t operator()(std::size_t n) const noexcept BDSM_NONBLOCKING {
    return n + (n >> shift) * gap;
  }
};

/// One per-mode column of a ModalBank, as a view: its base pointer and the addressing of its modes
/// (the overview). It owns no memory and holds no length: the arena or the StringLayout the bank's
/// storage came from owns the elements, and ModalBank::init(Storage) checks that a caller's span
/// covers extent() of its modes. Copied by value (a pointer and two small integers). No
/// synchronization: the thread that steps the bank reads it. T is the element type: the bank's
/// sample type, or const T for a read-only view (StringLayout::segment_column).
template <class T>
class ModeColumn {
 public:
  /// The largest gap a column takes, chunk_stride - chunk: gap_ holds it in 32 bits.
  /// ModalBank::init(Storage) refuses a block stride whose gap is larger.
  static constexpr std::size_t kMaxGap = 0xffffffffu;

  /// An empty contiguous column: data() is nullptr, chunk() kModeChunk, the gap 0. A bank's columns
  /// are empty until init, and again after a failed one; no mode may be read through one.
  constexpr ModeColumn() noexcept = default;
  /// The column at p whose chunks of `chunk` modes lie chunk_stride elements apart;
  /// chunk_stride == chunk is a contiguous column. Requires chunk a power of two and chunk <=
  /// chunk_stride <= chunk + kMaxGap, unchecked here (ModalBank::init(Storage) checks the stride):
  /// a larger gap would be cut to 32 bits, and a chunk that is not a power of two read as the
  /// power of two below it.
  constexpr ModeColumn(T* p, std::size_t chunk_stride, std::size_t chunk = kModeChunk) noexcept
      : p_(p), gap_(static_cast<std::uint32_t>(chunk_stride - chunk)), shift_(log2(chunk)) {}
  /// A contiguous column over s's elements (the gap 0, the default chunk); s's length is not kept.
  constexpr explicit ModeColumn(std::span<T> s) noexcept : p_(s.data()) {}

  /// Mode n's element: data()[n + (n >> shift) gap], integers only. No bounds check: n must be
  /// below the mode count the column was carved for. Every per-mode access outside the kernels
  /// reads this element, through operator[] (AnyModes) or at the address it gives (RunModes,
  /// column_dot, ModeOffsets).
  [[nodiscard]] constexpr T& operator[](std::size_t n) const noexcept BDSM_NONBLOCKING {
    return p_[n + (n >> shift_) * gap_];
  }
  /// The base pointer: mode 0's element. The mode kernels take it with the block stride
  /// (mode_kernels.hpp: kernels::Blocked), column_dot and the idle passes with offsets().
  [[nodiscard]] constexpr T* data() const noexcept BDSM_NONBLOCKING { return p_; }
  /// Modes per chunk, a power of two: 1 << shift.
  [[nodiscard]] constexpr std::size_t chunk() const noexcept BDSM_NONBLOCKING {
    return std::size_t{1} << shift_;
  }
  /// Elements from one chunk's first mode to the next chunk's: chunk() + gap.
  [[nodiscard]] constexpr std::size_t chunk_stride() const noexcept BDSM_NONBLOCKING {
    return chunk() + gap_;
  }
  /// This column's addressing without the base pointer: mode n at data() + offsets()(n), for every n.
  [[nodiscard]] constexpr ModeOffsets offsets() const noexcept BDSM_NONBLOCKING { return {gap_, shift_}; }
  /// Whether mode n is at data()[n] for every n: the gap is 0.
  [[nodiscard]] constexpr bool contiguous() const noexcept BDSM_NONBLOCKING { return gap_ == 0; }
  /// Whether column o has every mode at the same offset from its base as this one: one pass can then step
  /// through both (a quiet key's twin strings, cluster_quiet.hpp).
  [[nodiscard]] constexpr bool same_addressing(const ModeColumn& o) const noexcept BDSM_NONBLOCKING {
    return gap_ == o.gap_ && (gap_ == 0 || shift_ == o.shift_);
  }

  /// Elements from data() to one past mode n - 1's, for n modes in chunks of `chunk` at chunk
  /// stride s: the length a span needs to hold them, (n - 1) / chunk s + (n - 1) % chunk + 1, and 0
  /// for none. The last chunk ends at its last mode: the gap after it is not counted.
  /// ModalBank::init(Storage) checks each block column's span against it.
  [[nodiscard]] static constexpr std::size_t extent(std::size_t n, std::size_t s,
                                                    std::size_t chunk = kModeChunk) noexcept {
    return n == 0 ? 0 : (n - 1) / chunk * s + (n - 1) % chunk + 1;
  }

 private:
  /// log2 of the chunk, a power of two (of any other count, the floor).
  static constexpr unsigned log2(std::size_t chunk) noexcept {
    unsigned k = 0;
    while ((std::size_t{1} << (k + 1)) <= chunk) ++k;
    return k;
  }

  T* p_ = nullptr;         ///< mode 0's element (nullptr: an empty column)
  std::uint32_t gap_ = 0;  ///< chunk_stride - chunk, in elements, at most kMaxGap (0: contiguous)
  unsigned shift_ = 2;     ///< log2 of the chunk (2: kModeChunk's 4)
};

// -- Loop accesses: how a loop over a bank's modes reads its columns ----------------------------------------
// Each access returns a reference to mode n's element, the one operator[] gives, so every access
// reads the same values; they differ in how they find it. ModalBank::with_modes and with_mode_runs
// choose one per loop (the overview says why).

/// The access for columns known to be contiguous (every column of an arena bank: with_modes' common
/// case): mode n at data()[n], plain array indexing, which the compiler vectorizes as before columns
/// could be strided. On a strided column it would read the wrong element, so with_modes gives it
/// only when every column of the bank is contiguous.
struct ContiguousModes {
  /// Mode n of column c: c.data()[n].
  template <class T>
  BDSM_ALWAYS_INLINE constexpr T& operator()(const ModeColumn<T>& c,
                                             std::size_t n) const noexcept BDSM_NONBLOCKING {
    return c.data()[n];
  }
};
/// The access for any column (a StringLayout string's bank, in blocks): mode n through operator[],
/// one address computation per element.
struct AnyModes {
  /// Mode n of column c: c[n].
  template <class T>
  BDSM_ALWAYS_INLINE constexpr T& operator()(const ModeColumn<T>& c,
                                             std::size_t n) const noexcept BDSM_NONBLOCKING {
    return c[n];
  }
};
/// The access of with_modes' blocked form (ModalBank::with_mode_runs) in one run of modes that
/// starts at mode i0 and lies at consecutive elements of every column (in one chunk of a column in
/// blocks): mode n at n - i0 elements past the run's first, which each column gives once, so that
/// a loop over the run reads every column from one element, as ContiguousModes does, instead of
/// finding each mode's chunk (AnyModes). Only for the run's modes: a mode past its chunk lies a gap
/// further on.
struct RunModes {
  std::size_t i0 = 0;  ///< the run's first mode
  /// Mode n of column c, n in the run: (&c[i0])[n - i0].
  template <class T>
  BDSM_ALWAYS_INLINE constexpr T& operator()(const ModeColumn<T>& c,
                                             std::size_t n) const noexcept BDSM_NONBLOCKING {
    return (&c[i0])[n - i0];
  }
};

// ===========================================================================================================
// column_dot: simd::dot over two columns
// ===========================================================================================================

/// sum_i a[i] b[i] over modes [0, n), in T: simd::dot's operations on the same values in the same
/// order, through the columns' addressing, so it returns the bits simd::dot returns on contiguous
/// copies of the two columns, a NaN compared as a NaN (the overview). ModalBank::recompute_flows
/// calls it for a layout string's flows, sum_n w_an v_n, wherever a bank recomputes them from its
/// state (after set_state, clear, prepare(), and the sub-stepped keys' moves of a bank's state).
/// It reads modes [0, n) of each column and never a gap. Real-time safe; O(n). Two forms:
///   chunk-wise    both columns contiguous or in chunks of four or eight modes (every bank's): each
///                 lane vector's eight modes read as two runs of four consecutive elements, from two
///                 pointers moved by constant steps; lanes 0-3 and 4-7 as the SIMD layer's vectors (W
///                 lanes each, simd::chunk_width<T, 4>()), one multiply-add per mode in mode order,
///                 the lanes combined by simd::reduce_tree, simd::dot's tree; the tail (n % 8 modes)
///                 continues the lanes in scalar code from the same two runs.
///   mode by mode  any other chunk with a gap: every mode through operator[], in simd::dot's scalar
///                 order.
template <class T>
[[nodiscard]] BDSM_ALWAYS_INLINE T column_dot(ModeColumn<T> a, ModeColumn<T> b,
                                              std::size_t n) noexcept BDSM_NONBLOCKING {
  // simd::dot's eight lanes. A lane vector (eight modes) is read as two halves of four, each half J
  // vectors of W lanes (NEON and SSE2: two doubles or four floats; AVX2: four of either; the scalar
  // backend: one).
  constexpr std::size_t L = simd::kLanes;
  constexpr std::size_t H = L / 2;  // a half lane vector: four modes, consecutive in each column
  constexpr int W = simd::chunk_width<T, static_cast<int>(H)>();
  constexpr int J = static_cast<int>(H) / W;  // vectors per half
  using V = simd::vec<T, W>;
  // The shapes whose lane vectors lie as two runs of four at fixed offsets: contiguous, or chunks of
  // exactly four or eight modes. In any other chunk with a gap a run breaks, or its offset moves.
  const auto in_halves = [](const ModeColumn<T>& c) noexcept BDSM_NONBLOCKING {
    return c.contiguous() || c.chunk() == H || c.chunk() == L;
  };
  T lanes[L];  // the eight lanes as scalars: the tail's form, and the mode-by-mode form's
  std::size_t i = 0;
  if (in_halves(a) && in_halves(b)) [[likely]] {
    // 1. Chunk-wise. The steps are constants: in these shapes, from the first mode of any lane
    //    vector (a multiple of eight) the second half lies offsets()(4) elements on, and the next
    //    lane vector offsets()(8) (one chunk of eight; or two chunks of four, one per half).
    const T* const pa = a.data();
    const T* const pb = b.data();
    const std::size_t ha = a.offsets()(H);  // lanes 4-7 from lanes 0-3
    const std::size_t hb = b.offsets()(H);
    const std::size_t sa = a.offsets()(L);  // one lane vector to the next
    const std::size_t sb = b.offsets()(L);
    std::size_t oa = 0;  // mode i's element in each column
    std::size_t ob = 0;
    // acc[j] holds lanes j W to j W + W - 1: the first J vectors lanes 0-3, the next J lanes 4-7,
    // so the 2 J vectors hold the eight lanes in lane order, from +0, as simd::dot's acc does.
    V acc[2 * J];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < 2 * J; ++j) acc[j] = V::zero();
    // Each lane takes its mode of every lane vector in mode order, one multiply-add (bdsm::fmadd's
    // rule, lane by lane), as simd::dot's lane does.
    for (; i + L <= n; i += L, oa += sa, ob += sb) {
      BDSM_SIMD_UNROLL
      for (int j = 0; j < J; ++j)
        acc[j] = simd::fmadd(V::load(pa + oa + j * W), V::load(pb + ob + j * W), acc[j]);
      BDSM_SIMD_UNROLL
      for (int j = 0; j < J; ++j)
        acc[J + j] = simd::fmadd(V::load(pa + oa + ha + j * W), V::load(pb + ob + hb + j * W), acc[J + j]);
    }
    // No tail: the fixed tree over the eight lanes in lane order, simd::dot's.
    if (i == n) return simd::reduce_tree(acc);
    // 2. The tail (n % 8 modes): the lanes spilled in lane order, then mode i + l onto lane l, as
    //    simd::dot's scalar tail puts it; lanes 0-3 from the first half's run, the rest from the
    //    second's.
    BDSM_SIMD_UNROLL
    for (int j = 0; j < 2 * J; ++j) simd::store(lanes + j * W, acc[j]);
    std::size_t l = 0;
    for (; l < H && i < n; ++l, ++i) lanes[l] = bdsm::fmadd(pa[oa + l], pb[ob + l], lanes[l]);
    for (; i < n; ++l, ++i) lanes[l] = bdsm::fmadd(pa[oa + ha + (l - H)], pb[ob + hb + (l - H)], lanes[l]);
  } else {
    // 3. Any other shape: every mode through operator[], in simd::dot's scalar order (lane l takes
    //    modes l, l + 8, ...; the tail's modes continue from lane 0).
    for (T& x : lanes) x = T(0);
    for (; i + L <= n; i += L)
      for (std::size_t l = 0; l < L; ++l) lanes[l] = bdsm::fmadd(a[i + l], b[i + l], lanes[l]);
    for (std::size_t l = 0; i < n; ++i, ++l) lanes[l] = bdsm::fmadd(a[i], b[i], lanes[l]);
  }
  // The fixed tree over the eight lanes, simd::dot's (s01 + s23) + (s45 + s67).
  return simd::detail::tree<T, static_cast<int>(L)>(lanes);
}

}  // namespace bdsm
