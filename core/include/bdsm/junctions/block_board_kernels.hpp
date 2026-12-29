#pragma once
// -- Junctions / BlockBoard's kernels: the few loops in which a board in blocks spends its time -------------
// OBJECT:    products of small matrices, the first of them as it stands or turned over; how a few modes at a
//            time swing on under a block's forces, and what they say about the next block; a sum over the
//            lags inside a block; strings that pull at the springs of their own pins, solved from sample to
//            sample; the product with a symmetric complex matrix, which is the closed loop at one frequency.
// INVARIANT: every sum is added up in one order, which stands beside it, so a kernel's numbers depend neither
//            on the width of the machine's registers nor on how a caller cuts the work. (Builds that fuse a
//            multiply-add and builds that do not differ in the last digits: fp.hpp.) Nothing here allocates,
//            locks or calls the system.
// ENFORCED:  test: tests/cpp/test_block_board.cpp ("the board's kernels are the sums that they stand for",
//            each against its loops written out, in every size that the board uses; "strings behind their
//            own springs are solved from sample to sample"); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the compiler has it.
// SEE:       block_board.hpp (the model, and who calls what); closed_loop.hpp (where the matrices of the
//            closed loop come from); simd/simd.hpp (the registers); ADR-0012 9.
//
// The full soundboard in blocks takes some 800,000 multiplications a sample, nearly all of them in four
// loops: two products of matrices, the modes' own step, and the closed loop. All numbers are doubles, two in
// a register.
//
// How a matrix product keeps the machine busy. An Apple core starts four multiply-adds in every cycle, and
// each takes four cycles until its sum can be added to again. So at least sixteen sums have to be under way
// at a time, or the units wait. A tile of 4 rows and 6 registers of columns has 24, which with one register
// of B and four of A just fits into the 32 registers of the processor. That is all there is to `multiply`:
// the product is cut into such tiles, and every number that comes out is one chain over k = 0, 1, 2, ..:
//
//     c_in = ((a_i0 b_0n) + a_i1 b_1n) + a_i2 b_2n + ...
//
// The board reads many of its matrices both ways: by the same numbers a pattern moves the points and hears
// them, and a mode speaks and is pushed. For the way in, A is needed turned over,
//
//     c_in = ((a_0i b_0n) + a_1i b_1n) + a_2i b_2n + ...
//
// Nothing has to be stored twice for that. The four numbers of A that a step takes now stand side by side in
// one row of it, which is no harder to read than one from each of four rows. That is `multiply_turned`, with
// the same tiles. It costs what the other way costs, and what lies in memory once is read from there once.
//
// All registers here have 16 bytes, also on a machine that has longer ones. The full board is played live on
// Apple silicon, whose registers are those; elsewhere it is rendered, and one form is easier to keep right.

#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/simd/simd.hpp"
#include "bdsm/tables/loop_table.hpp"

namespace bdsm::block_board_detail {

inline constexpr int kBlock = 32;  ///< samples in a block

inline constexpr int kLanes = 2;        ///< the doubles that a register holds
using Vec = simd::vec<double, kLanes>;  ///< such a register
using Factors = simd::factors<Vec>;     ///< neighbouring numbers by which whole registers are multiplied

/// n numbers rounded up to whole registers: how far apart the rows of a small matrix stand.
constexpr int whole_registers(int n) noexcept { return (n + kLanes - 1) / kLanes * kLanes; }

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
template <int L, int Rows, int Columns>
BDSM_ALWAYS_INLINE void tile_step(const Factors (&a)[Rows], const double* b, int b_row,
                                  Vec (&sum)[Rows][Columns]) noexcept BDSM_NONBLOCKING {
  BDSM_SIMD_UNROLL
  for (int n = 0; n < Columns; ++n) {
    const Vec x = Vec::load(b + L * b_row + n * kLanes);
    BDSM_SIMD_UNROLL
    for (int i = 0; i < Rows; ++i) sum[i][n] = a[i].template fmadd<L>(x, sum[i][n]);
  }
  if constexpr (L + 1 < Factors::count) tile_step<L + 1, Rows, Columns>(a, b, b_row, sum);
}

/// c = a b, or c += a b, for Rows rows and Columns registers of columns, all sums in registers. `depth` is
/// the number of a's columns; the rows of a, b and c stand a_row, b_row and c_row numbers apart.
template <int Rows, int Columns>
inline void tile(int depth, const double* a, int a_row, const double* b, int b_row, double* c, int c_row,
                 bool add) noexcept BDSM_NONBLOCKING {
  Vec sum[Rows][Columns];
  BDSM_SIMD_UNROLL
  for (int i = 0; i < Rows; ++i) {
    BDSM_SIMD_UNROLL
    for (int n = 0; n < Columns; ++n) sum[i][n] = add ? Vec::load(c + i * c_row + n * kLanes) : Vec::zero();
  }
  int k = 0;
  for (; k + Factors::count <= depth; k += Factors::count) {
    Factors x[Rows];
    BDSM_SIMD_UNROLL
    for (int i = 0; i < Rows; ++i) x[i] = Factors::load(a + i * a_row + k);
    tile_step<0, Rows, Columns>(x, b + k * b_row, b_row, sum);
  }
  for (; k < depth; ++k) {  // fewer factors are left than a register holds
    BDSM_SIMD_UNROLL
    for (int i = 0; i < Rows; ++i) {
      const Vec x = Vec::broadcast(a[i * a_row + k]);
      BDSM_SIMD_UNROLL
      for (int n = 0; n < Columns; ++n)
        sum[i][n] = simd::fmadd(Vec::load(b + k * b_row + n * kLanes), x, sum[i][n]);
    }
  }
  BDSM_SIMD_UNROLL
  for (int i = 0; i < Rows; ++i) {
    BDSM_SIMD_UNROLL
    for (int n = 0; n < Columns; ++n) simd::store(c + i * c_row + n * kLanes, sum[i][n]);
  }
}

/// The rows that are left when they do not divide by the tile's: Rows of them or fewer.
template <int Rows, int Columns>
inline void rest_of_rows(int rows, int depth, const double* a, int a_row, const double* b, int b_row,
                         double* c, int c_row, bool add) noexcept BDSM_NONBLOCKING {
  if constexpr (Rows > 0) {
    if (rows == Rows)
      tile<Rows, Columns>(depth, a, a_row, b, b_row, c, c_row, add);
    else
      rest_of_rows<Rows - 1, Columns>(rows, depth, a, a_row, b, b_row, c, c_row, add);
  }
}

/// All rows, for Columns registers of columns.
template <int Columns>
inline void stripe(int rows, int depth, const double* a, int a_row, const double* b, int b_row, double* c,
                   int c_row, bool add) noexcept BDSM_NONBLOCKING {
  constexpr int kRows = tile_rows(Columns);
  int i = 0;
  for (; i + kRows <= rows; i += kRows)
    tile<kRows, Columns>(depth, a + i * a_row, a_row, b, b_row, c + i * c_row, c_row, add);
  rest_of_rows<kRows - 1, Columns>(rows - i, depth, a + i * a_row, a_row, b, b_row, c + i * c_row, c_row,
                                   add);
}

/// The columns that are left when they do not fill whole tiles: Columns registers of them or fewer.
template <int Columns>
inline void rest_of_columns(int registers, int rows, int depth, const double* a, int a_row, const double* b,
                            int b_row, double* c, int c_row, bool add) noexcept BDSM_NONBLOCKING {
  if constexpr (Columns > 0) {
    if (registers == Columns)
      stripe<Columns>(rows, depth, a, a_row, b, b_row, c, c_row, add);
    else
      rest_of_columns<Columns - 1>(registers, rows, depth, a, a_row, b, b_row, c, c_row, add);
  }
}

/// c = a b, or c += a b: rows x columns numbers, a having `depth` columns and b as many rows. The columns
/// fill whole registers. Each number of c is one chain over a's columns.
inline void multiply(int rows, int columns, int depth, const double* a, int a_row, const double* b, int b_row,
                     double* c, int c_row, bool add = false) noexcept BDSM_NONBLOCKING {
  constexpr int kWide = kTileColumns * kLanes;
  int n = 0;
  for (; n + kWide <= columns; n += kWide)
    stripe<kTileColumns>(rows, depth, a, a_row, b + n, b_row, c + n, c_row, add);
  rest_of_columns<kTileColumns - 1>((columns - n) / kLanes, rows, depth, a, a_row, b + n, b_row, c + n, c_row,
                                    add);
}

// -- With the first matrix turned over ----------------------------------------------------------------------

/// sum[i][n] += a's number i times x, which is register n of a row of b; and then the same for the numbers of
/// a after i.
template <int i, int Rows, int Columns>
BDSM_ALWAYS_INLINE void turned_step(const Factors* a, Vec x, int n,
                                    Vec (&sum)[Rows][Columns]) noexcept BDSM_NONBLOCKING {
  constexpr int kMany = Factors::count;
  sum[i][n] = a[i / kMany].template fmadd<i % kMany>(x, sum[i][n]);
  if constexpr (i + 1 < Rows) turned_step<i + 1, Rows, Columns>(a, x, n, sum);
}

/// c = a' b, a' being a turned over, for Rows of a's columns and Columns registers of columns, all sums in
/// registers: c_in = the sum over k of a_ki b_kn. `depth` is the number of rows that a and b have; those of a
/// are read in whole registers.
template <int Rows, int Columns>
inline void turned_tile(int depth, const double* a, int a_row, const double* b, int b_row, double* c,
                        int c_row) noexcept BDSM_NONBLOCKING {
  constexpr int kRegisters = (Rows + Factors::count - 1) / Factors::count;
  Vec sum[Rows][Columns];
  BDSM_SIMD_UNROLL
  for (int i = 0; i < Rows; ++i) {
    BDSM_SIMD_UNROLL
    for (int n = 0; n < Columns; ++n) sum[i][n] = Vec::zero();
  }
  for (int k = 0; k < depth; ++k) {
    Factors x[kRegisters];
    BDSM_SIMD_UNROLL
    for (int i = 0; i < kRegisters; ++i) x[i] = Factors::load(a + k * a_row + i * Factors::count);
    BDSM_SIMD_UNROLL
    for (int n = 0; n < Columns; ++n)
      turned_step<0, Rows, Columns>(x, Vec::load(b + k * b_row + n * kLanes), n, sum);
  }
  BDSM_SIMD_UNROLL
  for (int i = 0; i < Rows; ++i) {
    BDSM_SIMD_UNROLL
    for (int n = 0; n < Columns; ++n) simd::store(c + i * c_row + n * kLanes, sum[i][n]);
  }
}

/// The rows of c that are left when they do not divide by the tile's: Rows of them or fewer.
template <int Rows>
inline void rest_of_turned(int rows, int depth, const double* a, int a_row, const double* b, int b_row,
                           double* c, int c_row) noexcept BDSM_NONBLOCKING {
  if constexpr (Rows > 0) {
    if (rows == Rows)
      turned_tile<Rows, kTileColumns>(depth, a, a_row, b, b_row, c, c_row);
    else
      rest_of_turned<Rows - 1>(rows, depth, a, a_row, b, b_row, c, c_row);
  }
}

/// c = a' b: rows x columns numbers, a having `rows` columns, and a and b `depth` rows. Each number of c is
/// one chain over these. The rows of a are filled up to whole registers, and the columns fill whole tiles:
/// they are a multiple of 12, as a band's patterns in time are.
inline void multiply_turned(int rows, int columns, int depth, const double* a, int a_row, const double* b,
                            int b_row, double* c, int c_row) noexcept BDSM_NONBLOCKING {
  constexpr int kWide = kTileColumns * kLanes, kRows = tile_rows(kTileColumns);
  for (int n = 0; n < columns; n += kWide) {
    int i = 0;
    for (; i + kRows <= rows; i += kRows)
      turned_tile<kRows, kTileColumns>(depth, a + i, a_row, b + n, b_row, c + i * c_row + n, c_row);
    rest_of_turned<kRows - 1>(rows - i, depth, a + i, a_row, b + n, b_row, c + i * c_row + n, c_row);
  }
}

// ===========================================================================================================
// A panel of modes
// ===========================================================================================================
// A panel is some modes of a narrow band, their numbers side by side in registers. Over a block it does three
// things, and the first and the last of them are products of matrices as above, with the weights that say how
// much of each of the band's patterns along the bridges, r = 0, 1, 2, .., each mode has:
//
//     heard[t][mode] = the sum over r of in[r][t] weight[r][mode],       in turned over
//     modes_step, below: from what is heard to what is said
//     sum[r][t] += the sum over the modes of weight[r][mode] said[mode][t]
//
// The first is one tile, `turned_tile`, if the panel has its shape. So it has: 8 modes with 6 patterns in
// time are 24 sums, 4 with 8 are 16.

/// The modes of a panel whose patterns in time are `patterns` many, 6 or 8: four registers of them, or two.
constexpr int panel_modes(int patterns) noexcept { return (patterns == 6 ? 4 : 2) * kLanes; }

/// A panel over one block. into and out have [q, v][pattern][mode]: with what each pattern of the forces
/// pushes a mode's state, and with which patterns the state is seen. step has [qq, qv, vq, vv][mode], state
/// [q, v][mode].
///
///     state+ = step state + sum over t of into[t] heard[t],     said[mode][t] = out[t] state+
///
/// `said` has a row for each mode, whole registers (whole_registers(Patterns)), as a product of matrices
/// wants it. What stands behind the last pattern of a row is left alone.
template <int Modes, int Patterns>
inline void modes_step(const double* BDSM_RESTRICT into, const double* BDSM_RESTRICT out,
                       const double* BDSM_RESTRICT step, const double* BDSM_RESTRICT heard,
                       double* BDSM_RESTRICT state, double* BDSM_RESTRICT said) noexcept BDSM_NONBLOCKING {
  constexpr int kRow = whole_registers(Patterns);
  for (int m = 0; m < Modes; m += kLanes) {
    Vec into_q = Vec::zero(), into_v = Vec::zero();
    BDSM_SIMD_UNROLL
    for (int t = 0; t < Patterns; ++t) {
      const Vec f = Vec::load(heard + t * Modes + m);
      into_q = simd::fmadd(Vec::load(into + t * Modes + m), f, into_q);
      into_v = simd::fmadd(Vec::load(into + (Patterns + t) * Modes + m), f, into_v);
    }
    const Vec q0 = Vec::load(state + m), v0 = Vec::load(state + Modes + m);
    const Vec q = simd::fmadd(Vec::load(step + Modes + m), v0, simd::fmadd(Vec::load(step + m), q0, into_q));
    const Vec v = simd::fmadd(Vec::load(step + 3 * Modes + m), v0,
                              simd::fmadd(Vec::load(step + 2 * Modes + m), q0, into_v));
    simd::store(state + m, q);
    simd::store(state + Modes + m, v);
    alignas(16) double now[Patterns][kLanes];
    BDSM_SIMD_UNROLL
    for (int t = 0; t < Patterns; ++t) {
      const Vec of_q = simd::mul(Vec::load(out + t * Modes + m), q);
      simd::store(now[t], simd::fmadd(Vec::load(out + (Patterns + t) * Modes + m), v, of_q));
    }
    BDSM_SIMD_UNROLL
    for (int l = 0; l < kLanes; ++l) {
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
BDSM_ALWAYS_INLINE void lag_step(const Factors* a, const double* now,
                                 Vec (&sum)[4][4]) noexcept BDSM_NONBLOCKING {
  constexpr int kMany = Factors::count;
  BDSM_SIMD_UNROLL
  for (int i = 0; i < 4; ++i)
    sum[q][i] = a[q / kMany].template fmadd<q % kMany>(Vec::load(now - q + 2 * i), sum[q][i]);
  if constexpr (q + 1 < 4) lag_step<q + 1>(a, now, sum);
}

/// out[m] += sum over l = 0 .. m of lag[l] in[m - l], for the 32 samples of a block. The lags are added in
/// four chains, l = 0, 4, .., l = 1, 5, .. and so on, which are joined as (0 + 1) + (2 + 3). in and out may
/// not overlap.
inline void add_lags(const double* BDSM_RESTRICT lag, const double* BDSM_RESTRICT in,
                     double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
  using V = Vec;
  using F = Factors;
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
// Strings behind their own springs, one sample after the other
// ===========================================================================================================
// The strings of a key share the give of the wood around their pins (board_rows.hpp, RowGroup). If their ends
// are moved by c, and they pull r by themselves, how do they pull in the end, and how do the ends really
// move?
//
//     P = r + z * u,      u = c - y * P,      y(l) = give lags(l)            (* : the sum over the lags)
//
// Over a whole block that can be solved beforehand: P = q * r + z' * c, with tables q and z' for every pair
// of strings (closed_loop.hpp). For three strings each of them is nine sums over 32 lags. But within the
// block time runs one way. Once all samples before m are known, sample m is three equations with three
// unknowns, and their numbers are always the same. What is left to sum over the lags is z itself, once for
// each string. For the springs not even that is needed: their answer goes on by a rule (LoopSpring), and what
// all forces so far do is three numbers for each row. That is a third of the work, for the same answer.
//
// With s(m) for what the springs still do of the forces before, k(m) for what the strings answer to the moves
// before, and G = give P:
//
//     b = c - s,     e = k + z(0) b,     G = (1 + lags(0) give z(0))^-1 give e,
//     u = b - lags(0) G,                 P = e - lags(0) z(0) G
//
// Such a chain of sums keeps one unit of the processor busy and leaves three waiting. So four groups with as
// many strings each go through it side by side, a lane for each.

inline constexpr int kAbreast = 4;  ///< groups side by side

/// Numbers for the rows of four groups with N rows each, one for every sample: [sample][row][group].
template <int N>
using Lanes = double[kBlock][N][kAbreast];

/// How four groups of N strings answer.
template <int N>
struct Answers {
  alignas(kCacheLine) double z[kBlock][N][kAbreast];  ///< [lag][row][group] [N s/m]
  double settle[N][N][kAbreast];                      ///< (1 + lags(0) give z(0))^-1 give [1/kg]
};

/// pull[m + k] += sum over e = 0 .. m - 1 of z[m + k - e] move[e], for the four samples k = 0 .. 3 and m a
/// multiple of 4; the sum is one chain, the oldest move first. For Registers registers of rows, which begin
/// `first` numbers after the first; a sample has Row numbers.
template <int Registers, int Row>
BDSM_ALWAYS_INLINE void answer_moves_before(int m, int first, const double* BDSM_RESTRICT z,
                                            const double* BDSM_RESTRICT move,
                                            double* BDSM_RESTRICT pull) noexcept BDSM_NONBLOCKING {
  using V = Vec;
  constexpr int kTogether = 4;
  z += first, move += first, pull += (m * Row) + first;
  V sum[kTogether][Registers], lag[kTogether][Registers];  // lag[l % 4] is z(l), for the four l in use
  BDSM_SIMD_UNROLL
  for (int k = 0; k < kTogether; ++k) {
    BDSM_SIMD_UNROLL
    for (int i = 0; i < Registers; ++i) {
      sum[k][i] = V::load(pull + k * Row + 2 * i);
      if (k > 0) lag[k][i] = V::load(z + (m + k) * Row + 2 * i);
    }
  }
  for (int e = 0; e < m; e += kTogether) {
    // From one move to the next every lag gets shorter by one: three of the four are there already, and the
    // new one takes the place of the longest.
    BDSM_SIMD_UNROLL
    for (int j = 0; j < kTogether; ++j) {
      BDSM_SIMD_UNROLL
      for (int i = 0; i < Registers; ++i) {
        const V x = V::load(move + (e + j) * Row + 2 * i);
        lag[(kTogether - j) % kTogether][i] = V::load(z + (m - e - j) * Row + 2 * i);
        BDSM_SIMD_UNROLL
        for (int k = 0; k < kTogether; ++k)
          sum[k][i] = simd::fmadd(lag[(kTogether + k - j) % kTogether][i], x, sum[k][i]);
      }
    }
  }
  BDSM_SIMD_UNROLL
  for (int k = 0; k < kTogether; ++k) {
    BDSM_SIMD_UNROLL
    for (int i = 0; i < Registers; ++i) simd::store(pull + k * Row + 2 * i, sum[k][i]);
  }
}

/// Solves the equations above for four groups. pull has r before and P after, move c before and u after.
template <int N>
inline void solve_forward(const Answers<N>& by, const LoopSpring& spring, Lanes<N>& pull,
                          Lanes<N>& move) noexcept BDSM_NONBLOCKING {
  using V = Vec;
  constexpr int kTogether = 4;
  constexpr int kWide = kAbreast / kLanes;  // registers of a row
  // Registers of rows that go through the sums over the lags together. With three strings only half of them:
  // each needs four sums and four lags, and the processor has 32 registers.
  constexpr int kAll = N * kWide, kChunk = kAll > 4 ? kAll / 2 : kAll;
  const V minus_now = V::broadcast(-spring.now), first = V::broadcast(spring.first);
  const V second = V::broadcast(spring.second), turn = V::broadcast(spring.turn);
  const V minus_fade = V::broadcast(-spring.fade);
  // The resistance turns its sign in every sample; here the sum stays and the signs go in and out.
  const V leaves[2] = {V::broadcast(spring.resistance), V::broadcast(-spring.resistance)};
  V swing[N][kWide], next[N][kWide], left[N][kWide];  // s is swing + left or swing - left
  BDSM_SIMD_UNROLL
  for (int i = 0; i < N; ++i) {
    BDSM_SIMD_UNROLL
    for (int w = 0; w < kWide; ++w) swing[i][w] = next[i][w] = left[i][w] = V::zero();
  }
  for (int m = 0; m < kBlock; m += kTogether) {
    // 1. What the strings answer in these four samples to all moves before them.
    BDSM_SIMD_UNROLL
    for (int i = 0; i < kAll; i += kChunk)
      answer_moves_before<kChunk, N * kAbreast>(m, 2 * i, by.z[0][0], move[0][0], pull[0][0]);
    // 2. The four samples themselves.
    BDSM_SIMD_UNROLL
    for (int k = 0; k < kTogether; ++k) {
      const int now = m + k;
      V b[N][kWide], e[N][kWide];
      BDSM_SIMD_UNROLL
      for (int i = 0; i < N; ++i) {
        BDSM_SIMD_UNROLL
        for (int w = 0; w < kWide; ++w) {
          V known = V::load(pull[now][i] + 2 * w);
          BDSM_SIMD_UNROLL
          for (int j = 0; j < k; ++j)
            known = simd::fmadd(V::load(by.z[k - j][i] + 2 * w), V::load(move[m + j][i] + 2 * w), known);
          const V c = simd::sub(V::load(move[now][i] + 2 * w), swing[i][w]);
          b[i][w] = k % 2 == 0 ? simd::sub(c, left[i][w]) : simd::add(c, left[i][w]);
          e[i][w] = simd::fmadd(V::load(by.z[0][i] + 2 * w), b[i][w], known);
        }
      }
      BDSM_SIMD_UNROLL
      for (int i = 0; i < N; ++i) {
        BDSM_SIMD_UNROLL
        for (int w = 0; w < kWide; ++w) {
          V force = simd::mul(V::load(by.settle[i][0] + 2 * w), e[0][w]);  // G, on row i
          BDSM_SIMD_UNROLL
          for (int j = 1; j < N; ++j) force = simd::fmadd(V::load(by.settle[i][j] + 2 * w), e[j][w], force);
          const V gives = simd::mul(minus_now, force);
          simd::store(move[now][i] + 2 * w, simd::add(b[i][w], gives));
          simd::store(pull[now][i] + 2 * w, simd::fmadd(V::load(by.z[0][i] + 2 * w), gives, e[i][w]));
          // The spring's answer goes on by a sample.
          const V before = swing[i][w];
          swing[i][w] = simd::fmadd(first, force, simd::fmadd(turn, before, next[i][w]));
          next[i][w] = simd::fmadd(second, force, simd::mul(minus_fade, before));
          left[i][w] = simd::fmadd(leaves[k % 2], force, left[i][w]);
        }
      }
    }
  }
}

// ===========================================================================================================
// The closed loop at one frequency: a symmetric complex matrix over the points
// ===========================================================================================================
// It is stored from its diagonal down, in tiles of 4 x 4 points, strip below strip: strip i has the tiles
// 0 .. i, and a tile has four columns, each with 4 real parts and then 4 imaginary ones. One reading of a
// tile serves its rows and, turned over, its columns. So a matrix of 176 points, 30,976 complex numbers, is
// read as 15,840, and the way to memory is what this product costs.

inline constexpr int kStrip = 4;                 ///< points in a strip
inline constexpr int kTile = 32;                 ///< numbers in a tile
inline constexpr int kHalves = kStrip / kLanes;  ///< the registers that four points need
/// Where tile j <= i of strip i begins; tile_at(strips, 0) is the size of a matrix.
constexpr std::size_t tile_at(int i, int j) noexcept {
  const auto n = static_cast<std::size_t>(i);
  return kTile * (n * (n + 1) / 2 + static_cast<std::size_t>(j));
}

/// y[0 .. 3] += x.
BDSM_ALWAYS_INLINE void add_four(double* y, const Vec (&x)[kHalves]) noexcept BDSM_NONBLOCKING {
  BDSM_SIMD_UNROLL
  for (int h = 0; h < kHalves; ++h) simd::store(y + h * kLanes, simd::add(Vec::load(y + h * kLanes), x[h]));
}

/// What the strips to the left say to one strip: its four points, real and imaginary part, each in four
/// pieces (even and odd columns, products with the tile's real and imaginary parts) that need not wait for
/// each other.
struct StripSums {
  Vec re[4][kHalves];  ///< the pieces of the real part
  Vec im[4][kHalves];  ///< and of the imaginary one

  /// All sums at 0.
  BDSM_ALWAYS_INLINE StripSums() noexcept BDSM_NONBLOCKING {
    BDSM_SIMD_UNROLL
    for (int q = 0; q < 4; ++q) {
      BDSM_SIMD_UNROLL
      for (int h = 0; h < kHalves; ++h) re[q][h] = im[q][h] = Vec::zero();
    }
  }
  /// Column c of a tile times x's number c, and then the columns after c.
  template <int c>
  BDSM_ALWAYS_INLINE void column(const double* tile, const Factors* x_re,
                                 const Factors* x_im) noexcept BDSM_NONBLOCKING {
    constexpr int kMany = Factors::count;
    constexpr int o = c % 2 * 2, l = c % kMany;
    BDSM_SIMD_UNROLL
    for (int h = 0; h < kHalves; ++h) {
      const Vec r = Vec::load(tile + 8 * c + h * kLanes), j = Vec::load(tile + 8 * c + 4 + h * kLanes);
      re[o][h] = x_re[c / kMany].template fmadd<l>(r, re[o][h]);
      im[o][h] = x_im[c / kMany].template fmadd<l>(r, im[o][h]);
      re[o + 1][h] = x_im[c / kMany].template fmadd<l>(simd::neg(j), re[o + 1][h]);
      im[o + 1][h] = x_re[c / kMany].template fmadd<l>(j, im[o + 1][h]);
    }
    if constexpr (c + 1 < kStrip) column<c + 1>(tile, x_re, x_im);
  }
  /// Adds tile x, x being the four numbers (re, im) of the tile's columns.
  BDSM_ALWAYS_INLINE void add(const double* tile, const double* x_re,
                              const double* x_im) noexcept BDSM_NONBLOCKING {
    constexpr int kRegisters = kStrip / Factors::count;
    Factors by_re[kRegisters], by_im[kRegisters];
    BDSM_SIMD_UNROLL
    for (int i = 0; i < kRegisters; ++i) {
      by_re[i] = Factors::load(x_re + i * Factors::count);
      by_im[i] = Factors::load(x_im + i * Factors::count);
    }
    column<0>(tile, by_re, by_im);
  }
  /// Adds the four pieces, x[0] + x[1] and x[2] + x[3] first, to four numbers.
  BDSM_ALWAYS_INLINE static void put(const Vec (&x)[4][kHalves], double* y) noexcept BDSM_NONBLOCKING {
    Vec all[kHalves];
    BDSM_SIMD_UNROLL
    for (int h = 0; h < kHalves; ++h)
      all[h] = simd::add(simd::add(x[0][h], x[1][h]), simd::add(x[2][h], x[3][h]));
    add_four(y, all);
  }
};

/// What one strip says to the strips to its left, by the same tiles turned over: its four numbers, in
/// registers.
struct StripPush {
  Vec re[kHalves];  ///< the strip's real parts
  Vec im[kHalves];  ///< and its imaginary ones

  /// The four numbers at x_re and x_im.
  BDSM_ALWAYS_INLINE StripPush(const double* x_re, const double* x_im) noexcept BDSM_NONBLOCKING {
    BDSM_SIMD_UNROLL
    for (int h = 0; h < kHalves; ++h) {
      re[h] = Vec::load(x_re + h * kLanes);
      im[h] = Vec::load(x_im + h * kLanes);
    }
  }
  /// Adds (tile turned over) times the strip's numbers to the four points of the tile's columns: for each
  /// column a chain over its registers, a re - b im and a im + b re, and then its two lanes.
  BDSM_ALWAYS_INLINE void across(const double* tile, double* y_re,
                                 double* y_im) const noexcept BDSM_NONBLOCKING {
    Vec r[kStrip], i[kStrip];
    BDSM_SIMD_UNROLL
    for (int c = 0; c < kStrip; ++c) {
      BDSM_SIMD_UNROLL
      for (int h = 0; h < kHalves; ++h) {
        const Vec a = Vec::load(tile + 8 * c + h * kLanes), b = Vec::load(tile + 8 * c + 4 + h * kLanes);
        r[c] = h == 0 ? simd::mul(a, re[0]) : simd::fmadd(a, re[h], r[c]);
        i[c] = h == 0 ? simd::mul(a, im[0]) : simd::fmadd(a, im[h], i[c]);
        r[c] = simd::fmadd(simd::neg(b), im[h], r[c]);
        i[c] = simd::fmadd(b, re[h], i[c]);
      }
    }
    add_four(y_re, {simd::add_pairs(r[0], r[1]), simd::add_pairs(r[2], r[3])});
    add_four(y_im, {simd::add_pairs(i[0], i[1]), simd::add_pairs(i[2], i[3])});
  }
};

/// y += G x for all points, G in tiles as above. x and y have their real and imaginary parts apart.
inline void symmetric_product(int strips, const double* BDSM_RESTRICT matrix,
                              const double* BDSM_RESTRICT x_re, const double* BDSM_RESTRICT x_im,
                              double* BDSM_RESTRICT y_re,
                              double* BDSM_RESTRICT y_im) noexcept BDSM_NONBLOCKING {
  const double* tile = matrix;
  for (int i = 0; i < strips; ++i) {
    const StripPush own(x_re + kStrip * i, x_im + kStrip * i);
    StripSums sums;
    for (int j = 0; j < i; ++j, tile += kTile) {
      sums.add(tile, x_re + kStrip * j, x_im + kStrip * j);
      own.across(tile, y_re + kStrip * j, y_im + kStrip * j);
    }
    sums.add(tile, x_re + kStrip * i, x_im + kStrip * i);
    tile += kTile;
    StripSums::put(sums.re, y_re + kStrip * i);
    StripSums::put(sums.im, y_im + kStrip * i);
  }
}

/// The same if only the strips in[0 .. n_in - 1] push and only those out[0 .. n_out - 1] are asked for, both
/// in rising order. y is touched nowhere else.
inline void symmetric_product_some(const double* BDSM_RESTRICT matrix, const int* in, int n_in,
                                   const int* out, int n_out, const double* BDSM_RESTRICT x_re,
                                   const double* BDSM_RESTRICT x_im, double* BDSM_RESTRICT y_re,
                                   double* BDSM_RESTRICT y_im) noexcept BDSM_NONBLOCKING {
  for (int a = 0; a < n_out; ++a) {
    const int i = out[a];
    StripSums sums;
    for (int b = 0; b < n_in && in[b] <= i; ++b)
      sums.add(matrix + tile_at(i, in[b]), x_re + kStrip * in[b], x_im + kStrip * in[b]);
    StripSums::put(sums.re, y_re + kStrip * i);
    StripSums::put(sums.im, y_im + kStrip * i);
  }
  for (int b = 0; b < n_in; ++b) {
    const int i = in[b];
    const StripPush own(x_re + kStrip * i, x_im + kStrip * i);
    for (int a = 0; a < n_out && out[a] < i; ++a)
      own.across(matrix + tile_at(i, out[a]), y_re + kStrip * out[a], y_im + kStrip * out[a]);
  }
}

}  // namespace bdsm::block_board_detail
