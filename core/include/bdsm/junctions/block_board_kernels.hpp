#pragma once
// -- Junctions / BlockBoard's kernels: the few loops in which a board in blocks spends its time -------------
// OBJECT:    products of small matrices; what a few modes at a time hear of a block's forces, how they swing
//            on, and what they say about the next block; a sum over the lags inside a block; the product with
//            a symmetric complex matrix, which is the closed loop at one frequency.
// INVARIANT: every sum is added up in one order, which stands beside it, so a kernel's numbers depend neither
//            on the width of the machine's registers nor on how a caller cuts the work. (Builds that fuse a
//            multiply-add and builds that do not differ in the last digits: fp.hpp.) Nothing here allocates,
//            locks or calls the system.
// ENFORCED:  test: tests/cpp/test_block_board.cpp ("the board's kernels are the sums that they stand for",
//            each against its loops written out, in every size that the board uses); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the compiler has it.
// SEE:       block_board.hpp (the model, and who calls what); closed_loop.hpp (where the matrices of the
//            closed loop come from); simd/simd.hpp (the registers); ADR-0012 9.
//
// The full soundboard in blocks takes some 800,000 multiplications a sample, nearly all of them in five
// loops. They are written here once for two kinds of numbers: T = double, and T = float, where a register
// holds twice as many. Which signals may be floats is the board's affair (block_board.hpp, "Numbers"); a
// table that is stored as floats is widened as it is read where the signals are doubles.
//
// How a matrix product keeps the machine busy. An Apple core starts four multiply-adds in every cycle, and
// each takes four cycles until its sum can be added to again. So at least sixteen sums have to be under way
// at a time, or the units wait. A tile of 4 rows and 6 registers of columns has 24, which with one register
// of B and four of A just fits into the 32 registers of the processor. That is all there is to `multiply`:
// the product is cut into such tiles, and every number that comes out is one chain over k = 0, 1, 2, ..:
//
//     c_in = ((a_i0 b_0n) + a_i1 b_1n) + a_i2 b_2n + ...
//
// The panels of modes work the same way: 16 modes (8 in double) times 6 patterns in time are 24 sums.
//
// All registers here have 16 bytes, also on a machine that has longer ones. The full board is played live on
// Apple silicon, whose registers are those; elsewhere it is rendered, and one form is easier to keep right.

#include <cstddef>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm::block_board_detail {

inline constexpr int kBlock = 32;  ///< samples in a block

/// The numbers of type T that a register holds.
template <class T>
inline constexpr int kLanes = 16 / static_cast<int>(sizeof(T));
/// Such a register.
template <class T>
using Vec = simd::vec<T, kLanes<T>>;
/// Neighbouring numbers in memory by which whole registers are multiplied.
template <class T>
using Factors = simd::factors<Vec<T>>;

/// n numbers of type T rounded up to whole registers: how far apart the rows of a small matrix stand.
template <class T>
constexpr int whole_registers(int n) noexcept {
  return (n + kLanes<T> - 1) / kLanes<T> * kLanes<T>;
}

// ===========================================================================================================
// Products of small matrices
// ===========================================================================================================

/// The registers of columns in a tile: with 32 registers six, with 16 three.
inline constexpr int kTileColumns = simd::kBackend == simd::Backend::neon ? 6 : 3;
/// The rows of a tile with this many registers of columns: as many as leave registers for the factors.
constexpr int tile_rows(int columns) noexcept {
  if constexpr (kTileColumns == 6) return columns >= 4 ? 4 : columns == 3 ? 6 : 8;
  return columns >= 2 ? 4 : 8;
}

/// sum[i][n] += a[i]'s number L times row L of b, and then the same for the numbers after L.
template <int L, int Rows, int Columns, class T>
BDSM_ALWAYS_INLINE void tile_step(const Factors<T> (&a)[Rows], const T* b, int b_row,
                                  Vec<T> (&sum)[Rows][Columns]) noexcept BDSM_NONBLOCKING {
  BDSM_SIMD_UNROLL
  for (int n = 0; n < Columns; ++n) {
    const Vec<T> x = Vec<T>::load(b + L * b_row + n * kLanes<T>);
    BDSM_SIMD_UNROLL
    for (int i = 0; i < Rows; ++i) sum[i][n] = a[i].template fmadd<L>(x, sum[i][n]);
  }
  if constexpr (L + 1 < Factors<T>::count) tile_step<L + 1, Rows, Columns, T>(a, b, b_row, sum);
}

/// c = a b, or c += a b, for Rows rows and Columns registers of columns, all sums in registers. `depth` is
/// the number of a's columns; the rows of a, b and c stand a_row, b_row and c_row numbers apart.
template <int Rows, int Columns, class A, class T>
inline void tile(int depth, const A* a, int a_row, const T* b, int b_row, T* c, int c_row,
                 bool add) noexcept BDSM_NONBLOCKING {
  using V = Vec<T>;
  using F = Factors<T>;
  V sum[Rows][Columns];
  BDSM_SIMD_UNROLL
  for (int i = 0; i < Rows; ++i) {
    BDSM_SIMD_UNROLL
    for (int n = 0; n < Columns; ++n) sum[i][n] = add ? V::load(c + i * c_row + n * kLanes<T>) : V::zero();
  }
  int k = 0;
  for (; k + F::count <= depth; k += F::count) {
    F x[Rows];
    BDSM_SIMD_UNROLL
    for (int i = 0; i < Rows; ++i) x[i] = F::load(a + i * a_row + k);
    tile_step<0, Rows, Columns, T>(x, b + k * b_row, b_row, sum);
  }
  for (; k < depth; ++k) {  // fewer factors are left than a register holds
    BDSM_SIMD_UNROLL
    for (int i = 0; i < Rows; ++i) {
      const V x = V::broadcast(static_cast<T>(a[i * a_row + k]));
      BDSM_SIMD_UNROLL
      for (int n = 0; n < Columns; ++n)
        sum[i][n] = simd::fmadd(V::load(b + k * b_row + n * kLanes<T>), x, sum[i][n]);
    }
  }
  BDSM_SIMD_UNROLL
  for (int i = 0; i < Rows; ++i) {
    BDSM_SIMD_UNROLL
    for (int n = 0; n < Columns; ++n) simd::store(c + i * c_row + n * kLanes<T>, sum[i][n]);
  }
}

/// The rows that are left when they do not divide by the tile's: Rows of them or fewer.
template <int Rows, int Columns, class A, class T>
inline void rest_of_rows(int rows, int depth, const A* a, int a_row, const T* b, int b_row, T* c, int c_row,
                         bool add) noexcept BDSM_NONBLOCKING {
  if constexpr (Rows > 0) {
    if (rows == Rows)
      tile<Rows, Columns>(depth, a, a_row, b, b_row, c, c_row, add);
    else
      rest_of_rows<Rows - 1, Columns>(rows, depth, a, a_row, b, b_row, c, c_row, add);
  }
}

/// All rows, for Columns registers of columns.
template <int Columns, class A, class T>
inline void stripe(int rows, int depth, const A* a, int a_row, const T* b, int b_row, T* c, int c_row,
                   bool add) noexcept BDSM_NONBLOCKING {
  constexpr int kRows = tile_rows(Columns);
  int i = 0;
  for (; i + kRows <= rows; i += kRows)
    tile<kRows, Columns>(depth, a + i * a_row, a_row, b, b_row, c + i * c_row, c_row, add);
  rest_of_rows<kRows - 1, Columns>(rows - i, depth, a + i * a_row, a_row, b, b_row, c + i * c_row, c_row,
                                   add);
}

/// The columns that are left when they do not fill whole tiles: Columns registers of them or fewer.
template <int Columns, class A, class T>
inline void rest_of_columns(int registers, int rows, int depth, const A* a, int a_row, const T* b, int b_row,
                            T* c, int c_row, bool add) noexcept BDSM_NONBLOCKING {
  if constexpr (Columns > 0) {
    if (registers == Columns)
      stripe<Columns>(rows, depth, a, a_row, b, b_row, c, c_row, add);
    else
      rest_of_columns<Columns - 1>(registers, rows, depth, a, a_row, b, b_row, c, c_row, add);
  }
}

/// c = a b, or c += a b: rows x columns numbers, a having `depth` columns and b as many rows. The columns
/// fill whole registers. a may be floats where b and c are doubles. Each number of c is one chain over a's
/// columns.
template <class A, class T>
inline void multiply(int rows, int columns, int depth, const A* a, int a_row, const T* b, int b_row, T* c,
                     int c_row, bool add = false) noexcept BDSM_NONBLOCKING {
  constexpr int kWide = kTileColumns * kLanes<T>;
  int n = 0;
  for (; n + kWide <= columns; n += kWide)
    stripe<kTileColumns>(rows, depth, a, a_row, b + n, b_row, c + n, c_row, add);
  rest_of_columns<kTileColumns - 1>((columns - n) / kLanes<T>, rows, depth, a, a_row, b + n, b_row, c + n,
                                    c_row, add);
}

// ===========================================================================================================
// A panel of modes
// ===========================================================================================================

/// The modes of a panel whose patterns in time are `patterns` many, 6 or 8: four registers of them, or two.
template <class T>
constexpr int panel_modes(int patterns) noexcept {
  return (patterns == 6 ? 4 : 2) * kLanes<T>;
}

/// One row of `in` for modes_hear: pattern t from its register, and then the patterns after t.
template <int t, int Patterns, int Registers, class T>
BDSM_ALWAYS_INLINE void hear_step(const Factors<T>* x, const Vec<T> (&w)[Registers],
                                  Vec<T> (&sum)[Patterns][Registers]) noexcept BDSM_NONBLOCKING {
  constexpr int kMany = Factors<T>::count;
  BDSM_SIMD_UNROLL
  for (int m = 0; m < Registers; ++m) sum[t][m] = x[t / kMany].template fmadd<t % kMany>(w[m], sum[t][m]);
  if constexpr (t + 1 < Patterns) hear_step<t + 1, Patterns, Registers, T>(x, w, sum);
}

/// What a panel hears of the last block's forces: heard[t][mode] = sum over r of weight[r][mode] in[r][t], a
/// chain over r = 0 .. r_count - 1. The rows of `in` stand in_row numbers apart, whole registers. Where the
/// signals are doubles the weights are widened as they are read, and `kept` gets them for the way back; for
/// floats nothing is written there.
template <int Modes, int Patterns, class T>
inline void modes_hear(int r_count, const float* BDSM_RESTRICT weight, const T* BDSM_RESTRICT in, int in_row,
                       T* BDSM_RESTRICT heard,
                       [[maybe_unused]] T* BDSM_RESTRICT kept) noexcept BDSM_NONBLOCKING {
  using V = Vec<T>;
  using F = Factors<T>;
  constexpr int M = Modes / kLanes<T>;
  constexpr int P = (Patterns + F::count - 1) / F::count;
  V sum[Patterns][M];
  BDSM_SIMD_UNROLL
  for (int t = 0; t < Patterns; ++t) {
    BDSM_SIMD_UNROLL
    for (int m = 0; m < M; ++m) sum[t][m] = V::zero();
  }
  for (int r = 0; r < r_count; ++r) {
    V w[M];
    BDSM_SIMD_UNROLL
    for (int m = 0; m < M; ++m) {
      w[m] = V::load(weight + r * Modes + m * kLanes<T>);
      if constexpr (sizeof(T) > sizeof(float)) simd::store(kept + r * Modes + m * kLanes<T>, w[m]);
    }
    F x[P];
    BDSM_SIMD_UNROLL
    for (int p = 0; p < P; ++p) x[p] = F::load(in + r * in_row + p * F::count);
    hear_step<0, Patterns, M, T>(x, w, sum);
  }
  BDSM_SIMD_UNROLL
  for (int t = 0; t < Patterns; ++t) {
    BDSM_SIMD_UNROLL
    for (int m = 0; m < M; ++m) simd::store(heard + t * Modes + m * kLanes<T>, sum[t][m]);
  }
}

/// The lower (Half = 0) or upper lanes of a register of signals as doubles.
template <int Half>
BDSM_ALWAYS_INLINE Vec<double> widened(Vec<float> x) noexcept BDSM_NONBLOCKING {
  if constexpr (Half == 0)
    return simd::widen_lo(x);
  else
    return simd::widen_hi(x);
}
/// The same where the signals are doubles already: one half is all of it.
template <int Half>
BDSM_ALWAYS_INLINE Vec<double> widened(Vec<double> x) noexcept BDSM_NONBLOCKING {
  static_assert(Half == 0);
  return x;
}
/// And back: two registers of doubles rounded into one of floats.
BDSM_ALWAYS_INLINE Vec<float> narrowed(const Vec<double> (&x)[2]) noexcept BDSM_NONBLOCKING {
  return simd::narrow(x[0], x[1]);
}
/// And back where the signals are doubles: nothing to do.
BDSM_ALWAYS_INLINE Vec<double> narrowed(const Vec<double> (&x)[1]) noexcept BDSM_NONBLOCKING { return x[0]; }

/// The states of a register of modes over a block, two modes at a time, and where they stand then, in q and
/// v. step has [qq, qv, vq, vv][mode], state [q, v][mode]; into_q and into_v are what the forces give.
template <int Half, int Modes, class T>
BDSM_ALWAYS_INLINE void swing_on(const double* step, double* state, Vec<T> into_q, Vec<T> into_v,
                                 Vec<double> (&q)[kLanes<T> / 2],
                                 Vec<double> (&v)[kLanes<T> / 2]) noexcept BDSM_NONBLOCKING {
  using D = Vec<double>;
  constexpr int o = Half * 2;
  const D q0 = D::load(state + o), v0 = D::load(state + Modes + o);
  const D from_q = simd::fmadd(D::load(step + o), q0, widened<Half>(into_q));
  const D from_v = simd::fmadd(D::load(step + 2 * Modes + o), q0, widened<Half>(into_v));
  q[Half] = simd::fmadd(D::load(step + Modes + o), v0, from_q);
  v[Half] = simd::fmadd(D::load(step + 3 * Modes + o), v0, from_v);
  simd::store(state + o, q[Half]);
  simd::store(state + Modes + o, v[Half]);
  if constexpr (Half + 1 < kLanes<T> / 2) swing_on<Half + 1, Modes, T>(step, state, into_q, into_v, q, v);
}

/// A panel over one block. into and out have [q, v][pattern][mode]: with what each pattern of the forces
/// pushes a mode's state, and with which patterns the state is seen.
///
///     state+ = step state + sum over t of into[t] heard[t],     said[mode][t] = out[t] state+
///
/// The state and its step are doubles whatever T is, for the state is carried from block to block. `said` has
/// a row for each mode, whole registers (whole_registers(Patterns)), so that the way back is a product of
/// matrices like any other: sum[r][t] += sum over the modes of weight[r][mode] said[mode][t], which is
/// `multiply`. What stands behind the last pattern of a row is left alone.
template <int Modes, int Patterns, class T>
inline void modes_step(const float* BDSM_RESTRICT into, const float* BDSM_RESTRICT out,
                       const double* BDSM_RESTRICT step, const T* BDSM_RESTRICT heard,
                       double* BDSM_RESTRICT state, T* BDSM_RESTRICT said) noexcept BDSM_NONBLOCKING {
  using V = Vec<T>;
  constexpr int L = kLanes<T>, kRow = whole_registers<T>(Patterns);
  for (int m = 0; m < Modes; m += L) {
    V into_q = V::zero(), into_v = V::zero();
    BDSM_SIMD_UNROLL
    for (int t = 0; t < Patterns; ++t) {
      const V f = V::load(heard + t * Modes + m);
      into_q = simd::fmadd(V::load(into + t * Modes + m), f, into_q);
      into_v = simd::fmadd(V::load(into + (Patterns + t) * Modes + m), f, into_v);
    }
    Vec<double> q[L / 2], v[L / 2];
    swing_on<0, Modes, T>(step + m, state + m, into_q, into_v, q, v);
    const V now_q = narrowed(q), now_v = narrowed(v);
    alignas(16) T now[Patterns][L];
    BDSM_SIMD_UNROLL
    for (int t = 0; t < Patterns; ++t) {
      const V of_q = simd::mul(V::load(out + t * Modes + m), now_q);
      simd::store(now[t], simd::fmadd(V::load(out + (Patterns + t) * Modes + m), now_v, of_q));
    }
    BDSM_SIMD_UNROLL
    for (int l = 0; l < L; ++l) {
      BDSM_SIMD_UNROLL
      for (int t = 0; t < Patterns; ++t) said[(m + l) * kRow + t] = now[t][l];
    }
  }
}

// ===========================================================================================================
// A sum over the lags inside a block
// ===========================================================================================================

/// The lags l + q of eight samples for add_lags, and then those after q; `now` is where lag l reads its
/// input.
template <int q>
BDSM_ALWAYS_INLINE void lag_step(const Factors<double>* a, const double* now,
                                 Vec<double> (&sum)[4][4]) noexcept BDSM_NONBLOCKING {
  constexpr int kMany = Factors<double>::count;
  BDSM_SIMD_UNROLL
  for (int i = 0; i < 4; ++i)
    sum[q][i] = a[q / kMany].template fmadd<q % kMany>(Vec<double>::load(now - q + 2 * i), sum[q][i]);
  if constexpr (q + 1 < 4) lag_step<q + 1>(a, now, sum);
}

/// out[m] += sum over l = 0 .. m of lag[l] in[m - l], for the 32 samples of a block. The lags are added in
/// four chains, l = 0, 4, .., l = 1, 5, .. and so on, which are joined as (0 + 1) + (2 + 3). in and out may
/// not overlap.
inline void add_lags(const double* BDSM_RESTRICT lag, const double* BDSM_RESTRICT in,
                     double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
  using V = Vec<double>;
  using F = Factors<double>;
  // `in` behind 32 zeros, so that every lag may read back to before the block.
  alignas(kCacheLine) double late[2 * kBlock];
  for (int m = 0; m < kBlock; ++m) {
    late[m] = 0.0;
    late[kBlock + m] = in[m];
  }
  for (int m = 0; m < kBlock; m += 8) {
    V sum[4][4];
    BDSM_SIMD_UNROLL
    for (int q = 0; q < 4; ++q) {
      BDSM_SIMD_UNROLL
      for (int i = 0; i < 4; ++i) sum[q][i] = V::zero();
    }
    for (int l = 0; l < m + 8; l += 4) {
      F a[4 / F::count];
      BDSM_SIMD_UNROLL
      for (int i = 0; i < 4 / F::count; ++i) a[i] = F::load(lag + l + i * F::count);
      lag_step<0>(a, late + kBlock + m - l, sum);
    }
    BDSM_SIMD_UNROLL
    for (int i = 0; i < 4; ++i) {
      const V all = simd::add(simd::add(sum[0][i], sum[1][i]), simd::add(sum[2][i], sum[3][i]));
      simd::store(out + m + 2 * i, simd::add(V::load(out + m + 2 * i), all));
    }
  }
}

// ===========================================================================================================
// The closed loop at one frequency: a symmetric complex matrix over the points
// ===========================================================================================================
// It is stored from its diagonal down, in tiles of 4 x 4 points, strip below strip: strip i has the tiles
// 0 .. i, and a tile has four columns, each with 4 real parts and then 4 imaginary ones. One reading of a
// tile serves its rows and, turned over, its columns. So a matrix of 200 points, 40,000 complex numbers, is
// read as 20,400, and the way to memory is what this product costs.
//
// Whatever the numbers of x are, the answers y are doubles. With x in floats a sum runs in floats inside one
// tile only, and the tiles' sums are added as doubles: a product passes five roundings and not fifty. What
// they may do to the energy grows with their number (closed_loop.hpp).

inline constexpr int kStrip = 4;  ///< points in a strip
inline constexpr int kTile = 32;  ///< numbers in a tile
/// Where tile j <= i of strip i begins; tile_at(strips, 0) is the size of a matrix.
constexpr std::size_t tile_at(int i, int j) noexcept {
  const auto n = static_cast<std::size_t>(i);
  return kTile * (n * (n + 1) / 2 + static_cast<std::size_t>(j));
}

/// The registers that four points need.
template <class T>
inline constexpr int kHalves = kStrip / kLanes<T>;

/// y[0 .. 3] += x.
BDSM_ALWAYS_INLINE void add_four(double* y, const Vec<double> (&x)[2]) noexcept BDSM_NONBLOCKING {
  simd::store(y, simd::add(Vec<double>::load(y), x[0]));
  simd::store(y + 2, simd::add(Vec<double>::load(y + 2), x[1]));
}
/// The same for four floats.
BDSM_ALWAYS_INLINE void add_four(double* y, const Vec<float> (&x)[1]) noexcept BDSM_NONBLOCKING {
  add_four(y, {simd::widen_lo(x[0]), simd::widen_hi(x[0])});
}

/// The sums of the lanes of as many registers as one of them has lanes, side by side in one.
BDSM_ALWAYS_INLINE Vec<double> gathered(const Vec<double>* x) noexcept BDSM_NONBLOCKING {
  return simd::add_pairs(x[0], x[1]);
}
/// The same for floats: four registers, their lanes added in pairs and the pairs in pairs.
BDSM_ALWAYS_INLINE Vec<float> gathered(const Vec<float>* x) noexcept BDSM_NONBLOCKING {
  return simd::add_pairs(simd::add_pairs(x[0], x[1]), simd::add_pairs(x[2], x[3]));
}

/// What the strips to the left say to one strip: its four points, real and imaginary part, each in four
/// pieces (even and odd columns, products with the tile's real and imaginary parts) that need not wait for
/// each other.
template <class T>
struct StripSums {
  using V = Vec<T>;                     ///< a register of x's numbers
  static constexpr int H = kHalves<T>;  ///< of them for four points
  V re[4][H];                           ///< the pieces of the real part
  V im[4][H];                           ///< and of the imaginary one
  Vec<double> done_re[2];               ///< the sums of the tiles before this one, for T = float
  Vec<double> done_im[2];               ///< ...

  /// All sums at 0.
  BDSM_ALWAYS_INLINE StripSums() noexcept BDSM_NONBLOCKING {
    start();
    done_re[0] = done_re[1] = done_im[0] = done_im[1] = Vec<double>::zero();
  }
  /// The pieces at 0.
  BDSM_ALWAYS_INLINE void start() noexcept BDSM_NONBLOCKING {
    BDSM_SIMD_UNROLL
    for (int q = 0; q < 4; ++q) {
      BDSM_SIMD_UNROLL
      for (int h = 0; h < H; ++h) re[q][h] = im[q][h] = V::zero();
    }
  }
  /// Column c of a tile times x's number c, and then the columns after c.
  template <int c, class G>
  BDSM_ALWAYS_INLINE void column(const G* tile, const Factors<T>* x_re,
                                 const Factors<T>* x_im) noexcept BDSM_NONBLOCKING {
    constexpr int kMany = Factors<T>::count;
    constexpr int o = c % 2 * 2, l = c % kMany;
    BDSM_SIMD_UNROLL
    for (int h = 0; h < H; ++h) {
      const V r = V::load(tile + 8 * c + h * kLanes<T>), j = V::load(tile + 8 * c + 4 + h * kLanes<T>);
      re[o][h] = x_re[c / kMany].template fmadd<l>(r, re[o][h]);
      im[o][h] = x_im[c / kMany].template fmadd<l>(r, im[o][h]);
      re[o + 1][h] = x_im[c / kMany].template fmadd<l>(simd::neg(j), re[o + 1][h]);
      im[o + 1][h] = x_re[c / kMany].template fmadd<l>(j, im[o + 1][h]);
    }
    if constexpr (c + 1 < kStrip) column<c + 1>(tile, x_re, x_im);
  }
  /// Adds tile x, x being the four numbers (re, im) of the tile's columns.
  template <class G>
  BDSM_ALWAYS_INLINE void add(const G* tile, const T* x_re, const T* x_im) noexcept BDSM_NONBLOCKING {
    using F = Factors<T>;
    F by_re[kStrip / F::count], by_im[kStrip / F::count];
    BDSM_SIMD_UNROLL
    for (int i = 0; i < kStrip / F::count; ++i) {
      by_re[i] = F::load(x_re + i * F::count);
      by_im[i] = F::load(x_im + i * F::count);
    }
    column<0>(tile, by_re, by_im);
    if constexpr (std::is_same_v<T, float>) {  // the tile is done: its sums, as doubles
      const V r = joined(re, 0), i = joined(im, 0);
      done_re[0] = simd::add(done_re[0], simd::widen_lo(r));
      done_re[1] = simd::add(done_re[1], simd::widen_hi(r));
      done_im[0] = simd::add(done_im[0], simd::widen_lo(i));
      done_im[1] = simd::add(done_im[1], simd::widen_hi(i));
      start();
    }
  }
  /// The four pieces of register h as one.
  BDSM_ALWAYS_INLINE static V joined(const V (&x)[4][H], int h) noexcept BDSM_NONBLOCKING {
    return simd::add(simd::add(x[0][h], x[1][h]), simd::add(x[2][h], x[3][h]));
  }
  /// Adds the sums to the strip's four points.
  BDSM_ALWAYS_INLINE void put(double* y_re, double* y_im) const noexcept BDSM_NONBLOCKING {
    if constexpr (std::is_same_v<T, float>) {
      add_four(y_re, done_re);
      add_four(y_im, done_im);
    } else {
      add_four(y_re, {joined(re, 0), joined(re, 1)});
      add_four(y_im, {joined(im, 0), joined(im, 1)});
    }
  }
};

/// What one strip says to the strips to its left, by the same tiles turned over: its four numbers, in
/// registers.
template <class T>
struct StripPush {
  using V = Vec<T>;                     ///< a register of x's numbers
  static constexpr int H = kHalves<T>;  ///< of them for four points
  V re[H];                              ///< the strip's real parts
  V im[H];                              ///< and its imaginary ones

  /// The four numbers at x_re and x_im.
  BDSM_ALWAYS_INLINE StripPush(const T* x_re, const T* x_im) noexcept BDSM_NONBLOCKING {
    BDSM_SIMD_UNROLL
    for (int h = 0; h < H; ++h) {
      re[h] = V::load(x_re + h * kLanes<T>);
      im[h] = V::load(x_im + h * kLanes<T>);
    }
  }
  /// Adds (tile turned over) times the strip's numbers to the four points of the tile's columns: for each
  /// column a chain over its registers, a re - b im and a im + b re, and then the lanes in pairs.
  template <class G>
  BDSM_ALWAYS_INLINE void across(const G* tile, double* y_re, double* y_im) const noexcept BDSM_NONBLOCKING {
    V r[kStrip], i[kStrip];
    BDSM_SIMD_UNROLL
    for (int c = 0; c < kStrip; ++c) {
      BDSM_SIMD_UNROLL
      for (int h = 0; h < H; ++h) {
        const V a = V::load(tile + 8 * c + h * kLanes<T>), b = V::load(tile + 8 * c + 4 + h * kLanes<T>);
        r[c] = h == 0 ? simd::mul(a, re[0]) : simd::fmadd(a, re[h], r[c]);
        i[c] = h == 0 ? simd::mul(a, im[0]) : simd::fmadd(a, im[h], i[c]);
        r[c] = simd::fmadd(simd::neg(b), im[h], r[c]);
        i[c] = simd::fmadd(b, re[h], i[c]);
      }
    }
    if constexpr (std::is_same_v<T, float>) {
      add_four(y_re, {gathered(r)});
      add_four(y_im, {gathered(i)});
    } else {
      add_four(y_re, {gathered(r), gathered(r + 2)});
      add_four(y_im, {gathered(i), gathered(i + 2)});
    }
  }
};

/// y += G x for all points, G in tiles as above. x and y have their real and imaginary parts apart.
template <class G, class T>
inline void symmetric_product(int strips, const G* BDSM_RESTRICT matrix, const T* BDSM_RESTRICT x_re,
                              const T* BDSM_RESTRICT x_im, double* BDSM_RESTRICT y_re,
                              double* BDSM_RESTRICT y_im) noexcept BDSM_NONBLOCKING {
  const G* tile = matrix;
  for (int i = 0; i < strips; ++i) {
    const StripPush<T> own(x_re + kStrip * i, x_im + kStrip * i);
    StripSums<T> sums;
    for (int j = 0; j < i; ++j, tile += kTile) {
      sums.add(tile, x_re + kStrip * j, x_im + kStrip * j);
      own.across(tile, y_re + kStrip * j, y_im + kStrip * j);
    }
    sums.add(tile, x_re + kStrip * i, x_im + kStrip * i);
    tile += kTile;
    sums.put(y_re + kStrip * i, y_im + kStrip * i);
  }
}

/// The same if only the strips in[0 .. n_in - 1] push and only those out[0 .. n_out - 1] are asked for, both
/// in rising order. y is touched nowhere else.
template <class G, class T>
inline void symmetric_product_some(const G* BDSM_RESTRICT matrix, const int* in, int n_in, const int* out,
                                   int n_out, const T* BDSM_RESTRICT x_re, const T* BDSM_RESTRICT x_im,
                                   double* BDSM_RESTRICT y_re,
                                   double* BDSM_RESTRICT y_im) noexcept BDSM_NONBLOCKING {
  for (int a = 0; a < n_out; ++a) {
    const int i = out[a];
    StripSums<T> sums;
    for (int b = 0; b < n_in && in[b] <= i; ++b)
      sums.add(matrix + tile_at(i, in[b]), x_re + kStrip * in[b], x_im + kStrip * in[b]);
    sums.put(y_re + kStrip * i, y_im + kStrip * i);
  }
  for (int b = 0; b < n_in; ++b) {
    const int i = in[b];
    const StripPush<T> own(x_re + kStrip * i, x_im + kStrip * i);
    for (int a = 0; a < n_out && out[a] < i; ++a)
      own.across(matrix + tile_at(i, out[a]), y_re + kStrip * out[a], y_im + kStrip * out[a]);
  }
}

}  // namespace bdsm::block_board_detail
