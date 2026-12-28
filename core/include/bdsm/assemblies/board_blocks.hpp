#pragma once
// -- Assemblies / BoardBlocks: a soundboard's modes, a block of samples at a time ---------------------------
// OBJECT:    the modes of a soundboard, stepped B samples at a time while the bridge on it is solved
//            sample by sample: what the bridge's rows (its unknown motions) would do if nobody pushed, what
//            pushes of earlier samples of the block add to that, the rows' speeds, the sound at the
//            microphones, and the board's energy.
// INVARIANT: the step is ModalBank's, the same equations for every sample, rounded in another order: from the
//            same state and the same pushes the rows' speeds stay within rounding of the bank's. At a block's
//            edge the state is each mode's place and speed. The numbers do not depend on which thread runs
//            which part, nor on the vector width. No function of a block allocates, locks or calls the
//            system (BDSM_NONBLOCKING).
// ENFORCED:  test_board_blocks.cpp (against the bank, sample by sample; against the same step with 32 digits;
//            the energy balance of every block; parts in any order; blocks at rest that are not made; the
//            refusals); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the
//            compiler has it.
// SEE:       ADR-0017 3.1, 4 and Appendix A.1, A.3, A.4 (why blocks, and the derivations); modal_bank.hpp (a
//            mode's step and the port contract); bridge.hpp (the board and its high-band elements);
//            board_blocks.cpp (how the tables are made); cluster.hpp (the bridge's solution, which stands
//            between free_moves and push).
//
// Why blocks. A board's step visits every number of its mode shapes in every sample, and more than once: the
// rows' forces go into the modes, and the modes' speeds come back to the rows. On a board of many modes the
// way to memory is most of what that costs. Between two samples a mode needs nobody: it swings by itself, and
// what the rows' forces of the last few samples do to the rows can be tabulated. So the modes run B samples
// ahead at once, and take in B samples of forces at once, and the shapes come from memory once in B samples.
//
// A block has three parts, as a string's has (ADR-0017 3.1):
//
//   head    every mode B samples ahead by itself: how much the rows' speeds would change in each sample if
//           nobody pushed on the board from the block's start on
//   spine   sample by sample, on one thread: the head's number, plus what the pushes since the block's start
//           have caused, is what the bridge's solver needs; its forces come back and move the rows
//   tail    every mode takes the B samples of forces into its place and speed
//
// The tail of one block and the head of the next are one visit (part(p)), 32 modes at a time, and any thread
// may make it. For one block, with the solver between free_moves and push:
//
//   for every p:  part(p)                         the last block's tail, this block's head: any threads
//   begin()                                       one thread, after all parts
//   B times:      free_moves(a); solve; push(e)   one thread, sample by sample
//
// The model (modal_bank.hpp). In a sample of T seconds, h = T / 2, a mode (q, v) goes under the force u
//
//   dv = g x + y0 u,    v+ = v + dv,    q+ = q + h (v + v+),    x = (q, v),  g = (-c_q, -c_q h - delta)
//
// that is x+ = A x + b u with b = y0 (h, 1). Row i moves at the speed f_i = sum_n phi_in v_n, and a force e_j
// on row j is the force phi_jn e_j on mode n. So in sample m of a block the row's speed changes by
//
//   df_i(m) = sum_n phi_in g A^m x(0)  +  sum_{l < m} sum_j K(m - l)_ij e_j(l)  +  sum_j K(0)_ij e_j(m)
//
//   K(0)_ij = sum_n phi_in phi_jn y0           the bank's Y0
//   K(r)_ij = sum_n phi_in phi_jn g A^(r-1) b  what a push does r samples later
//
// The first sum is the head's, the second the spine's; both together are free_moves' answer, the bank's
// flow_free - flow_now. The third is what the solver decides, and push adds it.
//
// Head. z(m) = g A^m x(0) obeys z(m+1) = t z(m) - p z(m-1), with t = 2 - T c_q - delta the trace of A and p =
// 1 - delta its determinant: two multiplications for each mode and sample. Tail. With s(m) = u(m) + t s(m-1)
// - p s(m-2) the state at the block's end is A^B x(0) + b s(B-1) + (A - t) b s(B-2).
//
// Rounding (ADR-0017 A.3, A.4). These recursions would round worse than the bank does, but for four measures:
// - Slow modes go by differences. Below some 1.9 kHz (at 48 kHz) t is close to 2, and t z(m) - p z(m-1) takes
//   two nearly equal numbers from each other. There d(m+1) = p d(m) - (T c_q) z(m), z(m+1) = z(m) + d(m+1),
//   with 1 + p - t = T c_q, which is known exactly. The same in the tail. A chunk of eight modes goes this
//   way if one of them is slow.
// - A^B is applied in every block, so its rounding would add up. It is kept as a sum of two doubles, and its
//   products with the state are added up with what each rounding loses. So a block rounds the state once.
// - Every table is made with 32 digits and rounded once.
// - The rows' speeds are carried through the block from the forces, with the rounding of each addition kept
//   and given back at the next one, and once a control tick (32 samples) they are made anew from the modes,
//   by a sum with 32 digits. Whoever moves with a row (a string's end) takes move(i), the difference of these
//   speeds, the correction included, and so never drifts from the board.
//
// The high-band elements (bridge.hpp) are modes that touch one row each and die within a few samples. In
// tables they would be differences of large numbers. They go sample by sample, in free_moves and push.
//
// The microphones hear p = sum_n ra_n (v+ - v) / T + rv_n (v+ + v) / 2 (TwoAxisBridge::radiate). With v+ = v
// + dv that is the move of a row with the weights ra / T + rv / 2, plus the speed of a row with the weights
// rv. So a microphone is two rows that nobody pushes, and it costs what they cost.
//
// The vectors change no bit: a sum over modes runs in kLane lanes that are joined in one fixed tree, and
// every other sum is a chain of its own for each number that comes out.
//
// What it costs, and when it pays. With R rows, H rows counting the microphones' and N modes, a sample takes
// N (R + H) products in the parts, which threads can share, and R H (B + 1) / 2 in the spine, which they
// cannot. The bank takes 3 N R, and the microphones their own. So with many modes blocks win, by less work
// and by fewer ways to memory; with few modes the spine's sums are the larger part, and short blocks are the
// best. Measured on 2026-12-25 (Apple M2 Pro, one thread, ns a sample; bench_board_blocks.cpp):
//
//   board                               bank    blocks of 2     4      8     16   of 16, in the spine
//   the piano's simplified one, N = 81   920            700    700    820   1090    700
//   227 modes on the same rows          2350           1580   1500   1540   1760    750
//   1,884 modes on 132 rows            96300              -  38600      -  46000  15700
//
// For the simplified board as it is, blocks of 4 on the spine's own thread cost that thread as much as blocks
// of 16 whose parts others take. The block length is a template argument, so that a piano can choose.
//
// Not here: the strings and the solution of the bridge (junctions/cluster_blocks.hpp, which runs these blocks
// inside its own longer ones); blocks that run one block ahead on threads of their own, as ADR-0012's live
// board needs them; changes inside a block; sleep.

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// What a board is made of
// ===========================================================================================================

/// A mode that touches one row alone, with the weight 1: a high-band element of the bridge.
struct RowElement {
  int row = 0;   ///< the row it moves with
  ModeCoeffs c;  ///< its step (design_bilinear_mode)
};

/// Where BoardBlocks reads a board from, once, at plan time: its sizes, each mode's step, how strongly each
/// mode moves each row and sounds at each microphone, and the elements. BridgeSource reads today's bridge;
/// another board brings a source of its own.
template <class S>
concept BoardSource = requires(const S& s, int i, int n) {
  { s.modes() } -> std::same_as<int>;
  { s.rows() } -> std::same_as<int>;
  { s.mics() } -> std::same_as<int>;
  { s.elements() } -> std::same_as<int>;
  { s.fs_hz() } -> std::same_as<double>;
  { s.mode(n) } -> std::same_as<ModeCoeffs>;             // mode n's step at that rate
  { s.weight(i, n) } -> std::same_as<double>;            // phi_in, row i's speed per speed of mode n
  { s.mic_acceleration(i, n) } -> std::same_as<double>;  // ra [Pa s^2/m]
  { s.mic_velocity(i, n) } -> std::same_as<double>;      // rv [Pa s/m]
  { s.element(i) } -> std::same_as<RowElement>;
};

/// A TwoAxisBridge as a BoardSource: the rows are its board bank's ports, vertical ones first, the elements
/// its high band. The microphones come from the description that the bridge was built from, because a bridge
/// does not show its own. Both must outlive the source. Plan time.
template <class T>
class BridgeSource {
 public:
  /// `bridge`, and the description `d` that it was built from. Both are kept by address.
  BridgeSource(const TwoAxisBridge<T>& bridge, const BoardDescription& d) noexcept : bridge_(bridge), d_(d) {}
  /// The board's modes.
  [[nodiscard]] int modes() const noexcept { return bridge_.board().modes(); }
  /// Its rows: vertical ones first, then those across.
  [[nodiscard]] int rows() const noexcept { return bridge_.board().ports(); }
  /// Its microphones.
  [[nodiscard]] int mics() const noexcept { return bridge_.mics(); }
  /// The elements of its high band.
  [[nodiscard]] int elements() const noexcept { return bridge_.high_band_elements(); }
  /// The sample rate that it was built for [Hz].
  [[nodiscard]] double fs_hz() const noexcept { return bridge_.board().fs(); }
  /// Mode n as the bank has it, rounded to T. The mapped damping is delta / y0 (both hold the same divisor).
  [[nodiscard]] ModeCoeffs mode(int n) const noexcept {
    const ModalBank<T>& b = bridge_.board();
    ModeCoeffs c;
    c.c_q = b.c_q(n);
    c.delta = b.delta(n);
    c.y0 = b.y0(n);
    c.c_v = 0.5 * b.step() * c.c_q + c.delta;
    c.mass = b.mass(n);
    c.stiffness = b.stiffness(n);
    c.damping = c.delta / c.y0;
    return c;
  }
  /// How much of mode n's motion row i has.
  [[nodiscard]] double weight(int i, int n) const noexcept { return bridge_.board().weight(i, n); }
  /// What mode n's acceleration gives at microphone j [Pa per m/s^2].
  [[nodiscard]] double mic_acceleration(int j, int n) const noexcept { return d_.mic_accel[at(j, n)]; }
  /// ... and its speed [Pa per m/s].
  [[nodiscard]] double mic_velocity(int j, int n) const noexcept { return d_.mic_vel[at(j, n)]; }
  /// Element k, designed again from its physics as the bridge does it, since the bank does not show an
  /// element's coefficients.
  [[nodiscard]] RowElement element(int k) const noexcept {
    const HighBandElement& e = bridge_.high_band_element(k);
    RowElement r;
    r.row = bridge_.element_port(e);
    (void)design_bilinear_mode(e.mass_kg, e.resistance_kg_s, e.stiffness_n_m, fs_hz(), r.c);
    return r;
  }

 private:
  /// Where microphone j's number for mode n stands in the description.
  [[nodiscard]] std::size_t at(int j, int n) const noexcept {
    return static_cast<std::size_t>(j) * static_cast<std::size_t>(d_.modes) + static_cast<std::size_t>(n);
  }
  const TwoAxisBridge<T>& bridge_;
  const BoardDescription& d_;
};

// ===========================================================================================================
// The kernels, and what the plan prepares for them
// ===========================================================================================================

namespace board_blocks_detail {

inline constexpr int kPart = 32;  ///< modes of a part, which one thread visits as a whole
inline constexpr int kChunk = 8;  ///< modes that go in one form, by differences or not
inline constexpr int kLane = 4;   ///< lanes of a sum over modes: fixed, so that every vector width adds alike
/// The angle per sample [rad] below which a mode goes by differences: 1.9 kHz at 48 kHz.
inline constexpr double kSlowAngle = 0.25;

/// The columns of a part: for each of its modes one number of each kind. (c1, c2) are the recursion's
/// coefficients: (t, -p), or by differences (-(1 + p - t), p).
enum Column : int {
  kQ,    ///< place at the block's start [m]
  kV,    ///< speed at the block's start [m/s]
  kC1,   ///< the recursion's factor of the value before
  kC2,   ///< ... of the one before that, or of the difference before
  kAqq,  ///< A^B, rounded
  kAqv,  ///< ...
  kAvq,  ///< ...
  kAvv,  ///< ...
  kLqq,  ///< what A^B's rounding left over
  kLqv,  ///< ...
  kLvq,  ///< ...
  kLvv,  ///< ...
  kB1q,  ///< the state at the block's end per unit of the tail's first sum
  kB1v,  ///< ...
  kB2q,  ///< ... of its second
  kB2v,  ///< ...
  kG0q,  ///< the head's first value, from the place
  kG0v,  ///< ... from the speed
  kG1q,  ///< its second, or its first difference
  kG1v,  ///< ...
  kColumns
};

/// Mode c's numbers for blocks of `block` samples of T_s seconds into out[column * kPart], but for kQ and kV.
/// slow: by differences. With 32 digits, each rounded once. Plan time (board_blocks.cpp).
void make_mode(const ModeCoeffs& c, double T_s, int block, bool slow, double* out) noexcept;

/// What a push does after 0 to block - 1 samples: lag[r * (rows * heard) + j * heard + i] = K(r)_ij, from the
/// modes' coefficients (n of them) and their weights, phi[(n / kPart * heard + i) * kPart + n % kPart].
/// scratch has room for 2 n numbers. With 32 digits, each rounded once. O(n rows heard block); plan time.
void make_lags(std::span<const ModeCoeffs> modes, double T_s, const double* phi, int rows, int heard,
               int block, double* scratch, double* lag) noexcept;

/// The widest vector of doubles that a sum's lanes allow.
using Vec = simd::vec<double, simd::chunk_width<double, kLane>()>;
inline constexpr int kW = Vec::width;

// -- Sums that keep their rounding --------------------------------------------------------------------------

/// a + b = s + err, exactly (Knuth's two-sum; any sizes).
template <class V>
BDSM_ALWAYS_INLINE void two_sum(V a, V b, V& s, V& err) noexcept BDSM_NONBLOCKING {
  s = simd::add(a, b);
  const V bb = simd::sub(s, a);
  err = simd::add(simd::sub(a, simd::sub(s, bb)), simd::sub(b, bb));
}
/// a * b = p + err, exactly: by the fused instruction, or by Dekker's halves where a build has none.
template <class V>
BDSM_ALWAYS_INLINE void two_product(V a, V b, V& p, V& err) noexcept BDSM_NONBLOCKING {
  p = simd::mul(a, b);
  if constexpr (kFastFma<double>) {
    err = simd::fmadd(a, b, simd::neg(p));
  } else {
    const V split = V::broadcast(134217729.0);  // 2^27 + 1
    const V ca = simd::mul(split, a), cb = simd::mul(split, b);
    const V ah = simd::sub(ca, simd::sub(ca, a)), bh = simd::sub(cb, simd::sub(cb, b));
    const V al = simd::sub(a, ah), bl = simd::sub(b, bh);
    err = simd::sub(simd::mul(ah, bh), p);  // in this order every step is exact
    err = simd::add(err, simd::mul(ah, bl));
    err = simd::add(err, simd::mul(al, bh));
    err = simd::add(err, simd::mul(al, bl));
  }
}
/// (hi, lo) += (a, b), a sum of two doubles.
inline void add_to(double& hi, double& lo, double a, double b) noexcept BDSM_NONBLOCKING {
  using One = simd::ref<double, 1>;
  One s, e;
  two_sum(One::broadcast(hi), One::broadcast(a), s, e);
  const double low = e.lane[0] + (lo + b);
  hi = s.lane[0] + low;
  lo = low - (hi - s.lane[0]);
}
/// (m + dm) x + (k + dk) y + z, where dm and dk are what the rounding of m and k left over. What the products
/// and their sum lose is found and added to z, so the result is rounded once, at its own size. (dm x is less
/// than half of the last digit of m x: added to that product after it has been rounded, it would be lost
/// every time, and the map would be m again.)
template <class V>
BDSM_ALWAYS_INLINE V through(V m, V dm, V x, V k, V dk, V y, V z) noexcept BDSM_NONBLOCKING {
  V p, pe, r, re, s, se;
  two_product(m, x, p, pe);
  two_product(k, y, r, re);
  two_sum(p, r, s, se);
  const V left = simd::fmadd(dm, x, simd::fmadd(dk, y, simd::add(se, simd::add(pe, re))));
  return simd::add(s, simd::add(z, left));
}

// -- A part's work -----------------------------------------------------------------------------------------

/// N of a part's modes from n0 on: the forces z[m kPart + n] = sum_r phi[r kPart + n] e[r B + m], each a
/// chain over the rows in their order. M samples at a time: N M / kW sums side by side, as many as the units
/// keep busy.
template <int B, int M, int N>
inline void drive(const double* BDSM_RESTRICT phi, int n0, int rows, const double* BDSM_RESTRICT e,
                  double* BDSM_RESTRICT z) noexcept BDSM_NONBLOCKING {
  constexpr int J = N / kW;
  for (int m = 0; m < B; m += M) {
    Vec s[M][J];
    for (auto& x : s)
      for (Vec& y : x) y = Vec::zero();
    for (int r = 0; r < rows; ++r) {
      const double* w = phi + r * kPart + n0;
      const double* x = e + r * B + m;
      for (int k = 0; k < M; ++k) {
        const Vec xk = Vec::broadcast(x[k]);
        for (int j = 0; j < J; ++j) s[k][j] = simd::fmadd(Vec::load(w + j * kW), xk, s[k][j]);
      }
    }
    for (int k = 0; k < M; ++k)
      for (int j = 0; j < J; ++j) simd::store(z + (m + k) * kPart + n0 + j * kW, s[k][j]);
  }
}
/// The forces on the first `width` modes of a part (a multiple of kChunk).
template <int B>
inline void drive(const double* phi, int width, int rows, const double* e,
                  double* z) noexcept BDSM_NONBLOCKING {
  constexpr int M = B < 4 ? B : 4, N = kPart / M;
  int n = 0;
  for (; n + N <= width; n += N) drive<B, M, N>(phi, n, rows, e, z);
  for (; n < width; n += kChunk) drive<B, M, kChunk>(phi, n, rows, e, z);
}

/// I rows from i0 on: a part's share of their moves, y[i B + m] = sum_n phi[i kPart + n] z[m kPart + n], over
/// the part's first `width` modes in kLane sums that are joined in one order. M samples at a time.
template <int B, int M, int I>
inline void hear(const double* BDSM_RESTRICT phi, int width, int i0, const double* BDSM_RESTRICT z,
                 double* BDSM_RESTRICT y) noexcept BDSM_NONBLOCKING {
  constexpr int J = kLane / kW;
  for (int m = 0; m < B; m += M) {
    Vec s[I][M][J];
    for (auto& a : s)
      for (auto& b : a)
        for (Vec& c : b) c = Vec::zero();
    for (int n = 0; n < width; n += kLane)
      for (int a = 0; a < I; ++a)
        for (int k = 0; k < M; ++k)
          for (int j = 0; j < J; ++j)
            s[a][k][j] = simd::fmadd(Vec::load(phi + (i0 + a) * kPart + n + j * kW),
                                     Vec::load(z + (m + k) * kPart + n + j * kW), s[a][k][j]);
    for (int a = 0; a < I; ++a)
      for (int k = 0; k < M; ++k) y[(i0 + a) * B + m + k] = simd::reduce_tree(s[a][k]);
  }
}
/// A part's share of every row's moves; heard is a multiple of 4.
template <int B>
inline void hear(const double* phi, int width, int heard, const double* z,
                 double* y) noexcept BDSM_NONBLOCKING {
  constexpr int M = B < 2 ? B : 2, I = 8 / M;
  int i = 0;
  for (; i + I <= heard; i += I) hear<B, M, I>(phi, width, i, z, y);
  if constexpr (I > 4)
    for (; i < heard; i += 4) hear<B, M, 4>(phi, width, i, z, y);
}

/// The tail for a chunk of modes: B samples of forces z into the state (columns c, both at the chunk's first
/// mode). s(m) = z(m) + c1 s(m-1) + c2 s(m-2); by differences d(m) = z(m) + c1 s(m-1) + c2 d(m-1), s(m) =
/// s(m-1) + d(m). Then the last two sums' shares, and A^B x with them.
template <int B, bool Slow>
inline void tail(double* BDSM_RESTRICT c, const double* BDSM_RESTRICT z) noexcept BDSM_NONBLOCKING {
  constexpr int J = kChunk / kW;
  const auto col = [c](int k, int j) noexcept { return Vec::load(c + k * kPart + j * kW); };
  Vec c1[J], c2[J], a[J], b[J];
  for (int j = 0; j < J; ++j) {
    c1[j] = col(kC1, j), c2[j] = col(kC2, j);
    a[j] = Vec::load(z + j * kW), b[j] = Slow ? a[j] : Vec::zero();
  }
  for (int m = 1; m < B; ++m)
    for (int j = 0; j < J; ++j) {
      const Vec x = simd::fmadd(c1[j], a[j], simd::fmadd(c2[j], b[j], Vec::load(z + m * kPart + j * kW)));
      if constexpr (Slow)
        b[j] = x, a[j] = simd::add(a[j], x);
      else
        b[j] = a[j], a[j] = x;
    }
  for (int j = 0; j < J; ++j) {
    const Vec q = col(kQ, j), v = col(kV, j);
    const Vec q1 = simd::fmadd(col(kB2q, j), b[j], simd::mul(col(kB1q, j), a[j]));
    const Vec v1 = simd::fmadd(col(kB2v, j), b[j], simd::mul(col(kB1v, j), a[j]));
    simd::store(c + kQ * kPart + j * kW,
                through(col(kAqq, j), col(kLqq, j), q, col(kAqv, j), col(kLqv, j), v, q1));
    simd::store(c + kV * kPart + j * kW,
                through(col(kAvq, j), col(kLvq, j), q, col(kAvv, j), col(kLvv, j), v, v1));
  }
}

/// The head for a chunk of modes: z(m), by how much each mode's speed changes in sample m if nothing pushes.
template <int B, bool Slow>
inline void head(const double* BDSM_RESTRICT c, double* BDSM_RESTRICT z) noexcept BDSM_NONBLOCKING {
  constexpr int J = kChunk / kW;
  const auto col = [c](int k, int j) noexcept { return Vec::load(c + k * kPart + j * kW); };
  Vec c1[J], c2[J], a[J], b[J];
  for (int j = 0; j < J; ++j) {
    c1[j] = col(kC1, j), c2[j] = col(kC2, j);
    const Vec q = col(kQ, j), v = col(kV, j);
    const Vec z0 = simd::fmadd(col(kG0q, j), q, simd::mul(col(kG0v, j), v));
    const Vec z1 = simd::fmadd(col(kG1q, j), q, simd::mul(col(kG1v, j), v));
    a[j] = Slow ? simd::add(z0, z1) : z1, b[j] = Slow ? z1 : z0;
    simd::store(z + j * kW, z0);
    if constexpr (B > 1) simd::store(z + kPart + j * kW, a[j]);
  }
  for (int m = 2; m < B; ++m)
    for (int j = 0; j < J; ++j) {
      const Vec x = simd::fmadd(c1[j], a[j], simd::mul(c2[j], b[j]));
      if constexpr (Slow)
        b[j] = x, a[j] = simd::add(a[j], x);
      else
        b[j] = a[j], a[j] = x;
      simd::store(z + m * kPart + j * kW, a[j]);
    }
}

/// A part's share of the rows' speeds, sum_n phi[i kPart + n] v[n], as a sum of two doubles, out[2 i] and
/// out[2 i + 1]: the products and the additions with their rounding, in kLane sums joined in one order.
inline void speeds(const double* BDSM_RESTRICT phi, int width, int heard, const double* BDSM_RESTRICT v,
                   double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
  constexpr int J = kLane / kW;
  for (int i = 0; i < heard; ++i) {
    Vec s[J], e[J];
    for (int j = 0; j < J; ++j) s[j] = e[j] = Vec::zero();
    for (int n = 0; n < width; n += kLane)
      for (int j = 0; j < J; ++j) {
        Vec p, pe, se;
        two_product(Vec::load(phi + i * kPart + n + j * kW), Vec::load(v + n + j * kW), p, pe);
        two_sum(s[j], p, s[j], se);
        e[j] = simd::add(e[j], simd::add(se, pe));
      }
    double hi[kLane], lo[kLane];
    for (int j = 0; j < J; ++j) simd::store(hi + j * kW, s[j]), simd::store(lo + j * kW, e[j]);
    double a = 0.0, b = 0.0;
    for (int l = 0; l < kLane; ++l) add_to(a, b, hi[l], lo[l]);
    out[2 * i] = a, out[2 * i + 1] = b;
  }
}

// -- What the pushes do later -------------------------------------------------------------------------------
// The table of each lag is as large as a row times a row, and all of them together may be more than fits near
// the processor. So a table that has been fetched serves several pairs of samples: before sample m, with n
// the largest power of two that divides m, what the pushes of the n samples before it do in the n samples
// from it on is added at once. Every pair of samples of the block lies in exactly one such square.

/// Rows i0 to i0 + I of one lag's table k, for S pushes in a row: y[s heard + i] += sum_j k[j heard + i] e[s
/// rows + j], chains over the pushed rows j in their order.
template <int S, int I>
inline void answers(const double* BDSM_RESTRICT k, const double* BDSM_RESTRICT e, int rows, int heard, int i0,
                    double* BDSM_RESTRICT y) noexcept BDSM_NONBLOCKING {
  constexpr int J = I / kW;
  Vec a[S][J];
  for (int s = 0; s < S; ++s)
    for (int n = 0; n < J; ++n) a[s][n] = Vec::load(y + s * heard + i0 + n * kW);
  k += i0;
  for (int j = 0; j < rows; ++j, k += heard)
    for (int s = 0; s < S; ++s) {
      const Vec x = Vec::broadcast(e[s * rows + j]);
      for (int n = 0; n < J; ++n) a[s][n] = simd::fmadd(Vec::load(k + n * kW), x, a[s][n]);
    }
  for (int s = 0; s < S; ++s)
    for (int n = 0; n < J; ++n) simd::store(y + s * heard + i0 + n * kW, a[s][n]);
}
/// answers for all rows: in strips of as many as the registers hold sums for, 40 for one push and 20 for two.
template <int S>
inline void answers(const double* k, const double* e, int rows, int heard,
                    double* y) noexcept BDSM_NONBLOCKING {
  constexpr int kMost = 40 / S;
  for (int i = 0; i < heard;) {
    // The last two strips share what is left, so that neither is short: a short one waits for its own sums.
    const int left = heard - i;
    const int strip = left > 2 * kMost ? kMost : left > kMost ? (left + 7) / 8 * 4 : left;
    switch (strip / 4) {
      case 1:
        answers<S, 4>(k, e, rows, heard, i, y);
        break;
      case 2:
        answers<S, 8>(k, e, rows, heard, i, y);
        break;
      case 3:
        answers<S, 12>(k, e, rows, heard, i, y);
        break;
      case 4:
        answers<S, 16>(k, e, rows, heard, i, y);
        break;
      case 5:
        answers<S, 20>(k, e, rows, heard, i, y);
        break;
      default:
        if constexpr (S == 1) {
          if (strip == 24)
            answers<S, 24>(k, e, rows, heard, i, y);
          else if (strip == 28)
            answers<S, 28>(k, e, rows, heard, i, y);
          else if (strip == 32)
            answers<S, 32>(k, e, rows, heard, i, y);
          else if (strip == 36)
            answers<S, 36>(k, e, rows, heard, i, y);
          else
            answers<S, 40>(k, e, rows, heard, i, y);
        }
        break;
    }
    i += strip;
  }
}
/// The square before sample m > 0 (see above): lag as make_lags wrote it, the pushes e[l rows + j] of the
/// samples l < m, what they do in later samples y[l heard + i].
inline void square(const double* lag, const double* e, int m, int rows, int heard,
                   double* y) noexcept BDSM_NONBLOCKING {
  const int n = m & -m;  // the lowest bit
  const auto table = static_cast<std::ptrdiff_t>(rows) * heard;
  for (int r = 1; r < 2 * n; ++r) {
    const double* k = lag + r * table;
    // The pushes l whose sample l + r lies in the square, two at a time.
    int l = m - (r < n ? r : n);
    const int end = r < n ? m : m + n - r;
    for (; l + 2 <= end; l += 2) answers<2>(k, e + l * rows, rows, heard, y + (l + r) * heard);
    if (l < end) answers<1>(k, e + l * rows, rows, heard, y + (l + r) * heard);
  }
}

}  // namespace board_blocks_detail

// ===========================================================================================================
// The board
// ===========================================================================================================

/// What a block did with the board's energy [J], the sums over its samples: BankStepAudit's for a block.
struct BoardBlockAudit {
  double port_work = 0.0;           ///< what the rows' forces put in, T sum e fbar
  double dissipated = 0.0;          ///< what modes and elements lost
  double element_dissipated = 0.0;  ///< the elements' part of that: what goes to the high band's tail
  double gross_work = 0.0;          ///< the scale for rounding: T sum |e| max(|f|, |f+|)
  /// The energy of the difference between the state that the tail gave and the one that the same samples give
  /// one by one, in the bank's own arithmetic.
  double state_gap = 0.0;
};

/// What one sample did with the board's energy [J], for whoever audits sample by sample
/// (BoardBlocks::audit_sample).
struct BoardSampleAudit {
  double energy = 0.0;              ///< in modes and elements after it
  double dissipated = 0.0;          ///< what they lost in it
  double element_dissipated = 0.0;  ///< the elements' part of that
  double gross_work = 0.0;          ///< the scale for rounding: T sum |e| max(|f|, |f+|)
};

/// A board's modes in blocks of B samples (the file's overview). Built from a BoardSource at plan time; it
/// owns no memory, its columns lie in the arena. One block at a time: part(p) for every p on any threads,
/// begin(), then B times free_moves and push on one thread. Neither copied nor shared while a block is under
/// way.
template <int B>
class BoardBlocks {
  static_assert(B >= 1 && B <= kControlPeriod && (B & (B - 1)) == 0, "a block divides a control tick");

 public:
  static constexpr int kSamples = B;                        ///< samples in a block
  static constexpr int kPart = board_blocks_detail::kPart;  ///< modes in a part

  // =========================================================================================================
  // Building (plan time)
  // =========================================================================================================

  /// The arena bytes init() takes for a board of these sizes.
  static std::size_t required_bytes(int modes, int rows, int mics, int elements) noexcept {
    const Sizes s = sizes(modes, rows, mics);
    const std::size_t n = s.parts * kPartN;
    return Arena::bytes_for<double>(s.parts * board_blocks_detail::kColumns * kPartN) +  // col_
           Arena::bytes_for<double>(s.parts * s.heard * kPartN) +                        // phi_
           Arena::bytes_for<ModeCoeffs>(n) +                                             // mode_
           Arena::bytes_for<std::uint8_t>(n / kChunkN) +                                 // slow_
           Arena::bytes_for<double>(kB * s.rows * s.heard) +                             // lag_
           2 * Arena::bytes_for<double>(kB * s.rows) +         // by_row_, by_sample_
           Arena::bytes_for<double>(s.parts * s.heard * kB) +  // share_
           2 * Arena::bytes_for<double>(kB * s.heard) +        // free_, later_
           Arena::bytes_for<double>(s.parts * s.heard * 2) +   // anew_
           6 * Arena::bytes_for<double>(s.heard) +  // speed_, carry_, still_, answer_, move_, flow_
           Arena::bytes_for<double>(static_cast<std::size_t>(mics > 0 ? mics : 0)) +       // pressure_
           2 * Arena::bytes_for<double>(s.parts) +                                         // lost_, gap_
           Arena::bytes_for<int>(static_cast<std::size_t>(elements > 0 ? elements : 0)) +  // element_row_
           kElementColumns *                                                               // element_
               Arena::bytes_for<double>(static_cast<std::size_t>(elements > 0 ? elements : 0)) +
           Arena::bytes_for<double>(2 * n);  // scratch
  }

  /// Build the blocks of board s, at rest. invalid_argument for a size below 1 (microphones and elements: 0),
  /// a rate or a coefficient that is no mode's (c_q >= 0, 0 <= delta <= 2, y0 > 0, all finite), a weight that
  /// is not finite or an element on no row; out_of_memory for an arena too small. Either leaves it unusable
  /// (ready() is false). O(modes rows^2 B).
  template <BoardSource S>
  Status init(Arena& arena, const S& s) noexcept {
    using namespace board_blocks_detail;
    ready_ = false;
    if (s.modes() < 1 || s.rows() < 1 || s.mics() < 0 || s.elements() < 0) return Status::invalid_argument;
    if (!(s.fs_hz() > 0.0) || !std::isfinite(s.fs_hz())) return Status::invalid_argument;
    const Sizes z = sizes(s.modes(), s.rows(), s.mics());
    const std::size_t n = z.parts * kPartN;
    // 1. The memory.
    col_ = arena.alloc<double>(z.parts * kColumns * kPartN);
    phi_ = arena.alloc<double>(z.parts * z.heard * kPartN);
    mode_ = arena.alloc<ModeCoeffs>(n);
    slow_ = arena.alloc<std::uint8_t>(n / kChunkN);
    lag_ = arena.alloc<double>(kB * z.rows * z.heard);
    by_row_ = arena.alloc<double>(kB * z.rows);
    by_sample_ = arena.alloc<double>(kB * z.rows);
    share_ = arena.alloc<double>(z.parts * z.heard * kB);
    free_ = arena.alloc<double>(kB * z.heard);
    later_ = arena.alloc<double>(kB * z.heard);
    anew_ = arena.alloc<double>(z.parts * z.heard * 2);
    for (std::span<double>* x : {&speed_, &carry_, &still_, &answer_, &move_, &flow_})
      *x = arena.alloc<double>(z.heard);
    pressure_ = arena.alloc<double>(static_cast<std::size_t>(s.mics()));
    lost_ = arena.alloc<double>(z.parts);
    gap_ = arena.alloc<double>(z.parts);
    element_row_ = arena.alloc<int>(static_cast<std::size_t>(s.elements()));
    for (std::span<double>& x : element_) x = arena.alloc<double>(static_cast<std::size_t>(s.elements()));
    const std::span<double> scratch = arena.alloc<double>(2 * n);
    if (arena.failed()) return Status::out_of_memory;
    modes_ = s.modes(), rows_ = s.rows(), mics_ = s.mics(), parts_ = static_cast<int>(z.parts);
    heard_ = static_cast<int>(z.heard);
    last_ = (modes_ - (parts_ - 1) * kPart + kChunk - 1) / kChunk * kChunk;
    T_ = 1.0 / s.fs_hz(), h_ = 0.5 * T_;
    // 2. The modes and their weights. What fills the last part up is a mode of zeros that no row hears.
    for (int i = 0; i < parts_ * kPart; ++i) mode_[static_cast<std::size_t>(i)] = ModeCoeffs{};
    for (int i = 0; i < modes_; ++i) {
      const ModeCoeffs c = s.mode(i);
      if (!(c.c_q >= 0.0 && c.delta >= 0.0 && c.delta <= 2.0 && c.y0 > 0.0) || !std::isfinite(c.c_q) ||
          !std::isfinite(c.y0) || !(c.mass > 0.0))
        return Status::invalid_argument;
      mode_[static_cast<std::size_t>(i)] = c;
      double* phi = part_phi(i / kPart) + i % kPart;
      for (int r = 0; r < rows_; ++r) phi[r * kPart] = s.weight(r, i);
      for (int j = 0; j < mics_; ++j) {  // the two listening rows of a microphone (the overview)
        const double ra = s.mic_acceleration(j, i), rv = s.mic_velocity(j, i);
        phi[(rows_ + 2 * j) * kPart] = ra * s.fs_hz() + 0.5 * rv;
        phi[(rows_ + 2 * j + 1) * kPart] = rv;
      }
      for (int r = 0; r < rows_ + 2 * mics_; ++r)
        if (!std::isfinite(phi[r * kPart])) return Status::invalid_argument;
    }
    // 3. The recursions' form, chunk by chunk, and every mode's columns.
    for (int k = 0; k < parts_ * kPart; k += kChunk) {
      bool slow = false;
      for (int i = k; i < k + kChunk; ++i)
        slow = slow || (B > 1 && T_ * mode_[static_cast<std::size_t>(i)].c_q <
                                     board_blocks_detail::kSlowAngle * board_blocks_detail::kSlowAngle);
      slow_[static_cast<std::size_t>(k / kChunk)] = slow ? 1 : 0;
      for (int i = k; i < k + kChunk; ++i)
        make_mode(mode_[static_cast<std::size_t>(i)], T_, B, slow, part_columns(i / kPart) + i % kPart);
    }
    // 4. The answers to a push, and the elements.
    make_lags(mode_, T_, phi_.data(), rows_, heard_, B, scratch.data(), lag_.data());
    for (int k = 0; k < s.elements(); ++k) {
      const RowElement e = s.element(k);
      if (e.row < 0 || e.row >= rows_ || !(e.c.c_q >= 0.0 && e.c.delta >= 0.0 && e.c.y0 > 0.0))
        return Status::invalid_argument;
      element_row_[at(k)] = e.row;
      element_[kNcq][at(k)] = -e.c.c_q, element_[kNdk][at(k)] = -e.c.delta, element_[kY0][at(k)] = e.c.y0;
      element_[kGain][at(k)] = std::sqrt(e.c.damping);
      element_[kMass][at(k)] = e.c.mass, element_[kStiffness][at(k)] = e.c.stiffness;
    }
    ready_ = true;
    clear();
    return Status::ok;
  }

  /// init() has succeeded, and no later one failed.
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// Its modes, without those that fill up the last part.
  [[nodiscard]] int modes() const noexcept { return modes_; }
  /// Its rows.
  [[nodiscard]] int rows() const noexcept { return rows_; }
  /// Its microphones.
  [[nodiscard]] int mics() const noexcept { return mics_; }
  /// The elements on its rows.
  [[nodiscard]] int elements() const noexcept { return static_cast<int>(element_row_.size()); }
  /// How many parts a block's modes are cut into: one call of part() for each, on any thread.
  [[nodiscard]] int parts() const noexcept { return parts_; }
  /// `bank` has as many modes, rows and elements as this board: load() and store() go through all of them.
  /// (That they are the same modes in the same order is the caller's to know.)
  template <class T>
  [[nodiscard]] bool fits(const ModalBank<T>& bank) const noexcept {
    return bank.modes() == modes_ && bank.ports() == rows_ && bank.elements() == elements();
  }

  // =========================================================================================================
  // The state at a block's edge
  // =========================================================================================================

  /// At rest, before a first block.
  void clear() noexcept BDSM_NONBLOCKING {
    for (int p = 0; p < parts_; ++p) {
      double* c = part_columns(p);
      for (int i = 0; i < kPart; ++i)
        c[board_blocks_detail::kQ * kPart + i] = c[board_blocks_detail::kV * kPart + i] = 0.0;
    }
    for (const ElementColumn k : {kPlaceNow, kSpeedNow, kStill, kDrive})
      for (double& x : element_[k]) x = 0.0;
    start_anew();
  }

  /// Take the state of the board bank that the source read: every mode's and element's place and speed as
  /// they stand. The next block begins there. O(modes + elements).
  template <class T>
  void load(const ModalBank<T>& bank) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < modes_; ++i) set_mode_state(i, bank.position(i), bank.velocity(i));
    // The places that fill up the last part are inert, but a push that was no number has reached them too.
    for (int i = modes_; i < parts_ * kPart; ++i) set_mode_state(i, 0.0, 0.0);
    for (int k = 0; k < elements(); ++k) {
      element_[kPlaceNow][at(k)] = bank.element_position(k);
      element_[kSpeedNow][at(k)] = bank.element_velocity(k);
    }
    start_anew();
  }
  /// Give the state back to that bank. Between blocks, after settle(). O(modes rows).
  template <class T>
  void store(ModalBank<T>& bank) const noexcept BDSM_NONBLOCKING {
    bank.set_states([this](int n) noexcept BDSM_NONBLOCKING { return position(n); },
                    [this](int n) noexcept BDSM_NONBLOCKING { return velocity(n); });
    bank.set_element_states([this](int k) noexcept BDSM_NONBLOCKING { return element_[kPlaceNow][at(k)]; },
                            [this](int k) noexcept BDSM_NONBLOCKING { return element_[kSpeedNow][at(k)]; });
  }

  /// Mode n's place at the start of the block under way (after settle(): now) [m].
  [[nodiscard]] double position(int n) const noexcept BDSM_NONBLOCKING {
    return part_columns(n / kPart)[n % kPart];
  }
  /// Mode n's speed then [m/s].
  [[nodiscard]] double velocity(int n) const noexcept BDSM_NONBLOCKING {
    return part_columns(n / kPart)[board_blocks_detail::kV * kPart + n % kPart];
  }
  /// Put mode n at place q [m] with speed v [m/s]. Between blocks, after settle() or before the first.
  void set_mode_state(int n, double q, double v) noexcept BDSM_NONBLOCKING {
    double* c = part_columns(n / kPart) + n % kPart;
    c[board_blocks_detail::kQ * kPart] = q;
    c[board_blocks_detail::kV * kPart] = v;
    known_ = false;
  }

  /// The energy in modes and elements [J] after the last push. Between two blocks and at a block's start that
  /// is O(modes); inside a block, where the modes stand at its start, O(modes rows) for each sample since.
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING {
    double e = 0.0;
    modes_now([&](int i, double q, double v, double /*lost*/) noexcept BDSM_NONBLOCKING {
      const ModeCoeffs& c = mode_[static_cast<std::size_t>(i)];
      e += 0.5 * (c.mass * v * v + c.stiffness * q * q);
    });
    for (std::size_t k = 0; k < element_row_.size(); ++k) {
      const double q = element_[kPlaceNow][k], v = element_[kSpeedNow][k];
      e += 0.5 * (element_[kMass][k] * v * v + element_[kStiffness][k] * q * q);
    }
    return e;
  }

  /// What the last push's sample did with the energy. O(modes rows) for each sample since the block's start.
  [[nodiscard]] BoardSampleAudit audit_sample() const noexcept BDSM_NONBLOCKING {
    BoardSampleAudit a;
    a.energy = energy();
    modes_now([&](int, double, double, double lost) noexcept BDSM_NONBLOCKING { a.dissipated += lost; });
    for (const double u : element_[kDrive]) a.element_dissipated = fmadd(T_ * u, u, a.element_dissipated);
    a.dissipated += a.element_dissipated;
    const double* const e = &by_sample_[at((m_ > 0 ? m_ - 1 : 0) * rows_)];
    for (int i = 0; i < rows_; ++i) {
      const double after = flow_[at(i)], before = after - move_[at(i)];
      a.gross_work =
          fmadd(T_ * std::fabs(e[i]), std::fmax(std::fabs(before), std::fabs(after)), a.gross_work);
    }
    return a;
  }

  // =========================================================================================================
  // A block
  // =========================================================================================================

  /// Part p of the next block: its modes take in the forces of the block that has ended (none before the
  /// first), and run B samples ahead. For every p in [0, parts()) once, after the last push and before
  /// begin(), each on any thread: a part writes its own modes and its own share only. Audit: also what its
  /// modes lost in the block that has ended.
  template <bool Audit = false>
  void part(int p) noexcept BDSM_NONBLOCKING {
    using namespace board_blocks_detail;
    alignas(64) double z[kPart * B];
    if (started_) take_in<Audit>(p, z);
    // The head: every mode's moves, then the rows' sums over them; and once a control tick the rows' speeds
    // as the modes have them now.
    double* c = part_columns(p);
    const double* phi = part_phi(p);
    const int modes = width(p);
    for (int k = 0; k < modes; k += kChunk)
      slow(p, k) ? head<B, true>(c + k, z + k) : head<B, false>(c + k, z + k);
    hear<B>(phi, modes, heard_, z, &share_[at(p * heard_ * B)]);
    if (reads_anew()) speeds(phi, modes, heard_, c + kV * kPart, &anew_[at(p * heard_ * 2)]);
  }

  /// The parts' shares together, in the order of the parts: the rows' free moves of the block and their
  /// speeds at its start. After every part(), on one thread; then the block's samples. audit() now tells of
  /// the block before.
  void begin() noexcept BDSM_NONBLOCKING {
    using namespace board_blocks_detail;
    // 1. The rows' free moves, now sample by sample; nothing has been pushed yet.
    for (int i = 0; i < heard_; ++i) {
      double x[B];
      for (int m = 0; m < B; ++m) x[m] = share_[at(i * B + m)];
      for (int p = 1; p < parts_; ++p)
        for (int m = 0; m < B; ++m) x[m] += share_[at((p * heard_ + i) * B + m)];
      for (int m = 0; m < B; ++m) free_[at(m * heard_ + i)] = x[m];
    }
    for (double& y : later_) y = 0.0;
    // 2. Once a control tick, the speeds that are carried from the forces are made anew from the modes.
    //    What a row was last said to do (flow_) stays, so that the correction is in its next move and is
    //    handed on.
    if (reads_anew()) {
      correction_ = 0.0;
      for (int i = 0; i < heard_; ++i) {
        double hi = 0.0, lo = 0.0;
        for (int p = 0; p < parts_; ++p) {
          const double* a = &anew_[at((p * heard_ + i) * 2)];
          add_to(hi, lo, a[0], a[1]);
        }
        if (known_ && i < rows_)
          correction_ = std::fmax(correction_, std::fabs((hi - speed_[at(i)]) + (lo - carry_[at(i)])));
        speed_[at(i)] = hi, carry_[at(i)] = lo;
      }
    }
    if (!known_) {
      for (int i = 0; i < heard_; ++i) flow_[at(i)] = speed_[at(i)];
      for (std::size_t k = 0; k < element_row_.size(); ++k)
        flow_[at(element_row_[k])] += element_[kSpeedNow][k];
      known_ = true;
    }
    block_ = (block_ + 1) % kTick;
    close_books();
    started_ = true;
    m_ = 0;
  }

  /// `blocks` whole blocks of a board at rest on which nothing pushes, without making them: to be called
  /// after the begin() that follows a clear(), or a load() of a bank at rest. Every bit after it is as if
  /// they had been made. All that they would leave behind is the place in the control tick, by which the
  /// rows' speeds are made anew.
  void stay_at_rest(int blocks) noexcept BDSM_NONBLOCKING { block_ = (block_ + blocks) % kTick; }

  /// By how much each row's speed [m/s] changes in the block's next sample if nothing pushes on the board in
  /// it: a[i], the bank's flow_free - flow_now, for the solver. rows() values. Call it once, before push.
  void free_moves(double* a) noexcept BDSM_NONBLOCKING {
    using namespace board_blocks_detail;
    // 1. The modes: the head's number, and what the block's earlier pushes do now.
    if (m_ > 0) square(lag_.data(), by_sample_.data(), m_, rows_, heard_, later_.data());
    const std::size_t row = at(m_ * heard_);
    for (std::size_t i = 0; i < still_.size(); ++i) still_[i] = free_[row + i] + later_[row + i];
    for (int i = 0; i < rows_; ++i) a[i] = still_[at(i)];
    // 2. The elements, in ModalBank's arithmetic.
    const int n = elements();
    const double* BDSM_RESTRICT ncq = element_[kNcq].data();
    const double* BDSM_RESTRICT ndk = element_[kNdk].data();
    const double* BDSM_RESTRICT q = element_[kPlaceNow].data();
    const double* BDSM_RESTRICT v = element_[kSpeedNow].data();
    double* BDSM_RESTRICT dv = element_[kStill].data();
    for (int k = 0; k < n; ++k) dv[k] = fmadd(ncq[k], fmadd(h_, v[k], q[k]), ndk[k] * v[k]);
    for (int k = 0; k < n; ++k) a[element_row_[at(k)]] += dv[k];
  }

  /// The sample's forces e[i] [N] on the rows (known and solved ones together): they move the rows, the
  /// microphones hear it, and the modes will take them in at the block's end. Audit: the work they do.
  template <bool Audit = false>
  void push(const double* e) noexcept BDSM_NONBLOCKING {
    using namespace board_blocks_detail;
    double* kept = &by_sample_[at(m_ * rows_)];
    for (int j = 0; j < rows_; ++j) kept[j] = by_row_[at(j * B + m_)] = e[j];
    // 1. The rows' speeds from the modes: + (free move + this push's answer), the rounding carried along.
    for (double& y : answer_) y = 0.0;
    answers<1>(lag_.data(), e, rows_, heard_, answer_.data());
    for (int j = 0; j < mics_; ++j) pressure_[at(j)] = speed_[at(rows_ + 2 * j + 1)];  // before the sample
    for (int i = 0; i < heard_; i += kW) {
      const Vec f = Vec::load(&speed_[at(i)]);
      const Vec d = simd::add(Vec::load(&still_[at(i)]),
                              simd::add(Vec::load(&answer_[at(i)]), Vec::load(&carry_[at(i)])));
      Vec f1, left;
      two_sum(f, d, f1, left);
      simd::store(&speed_[at(i)], f1), simd::store(&carry_[at(i)], left), simd::store(&move_[at(i)], d);
    }
    for (int j = 0; j < mics_; ++j) pressure_[at(j)] += move_[at(rows_ + 2 * j)];
    // 2. The elements' step, and the rows' whole speeds, theirs in them. A row's move is their difference.
    double* const v1 = answer_.data();  // free again: the answers are in the speeds
    for (int i = 0; i < rows_; ++i) v1[i] = speed_[at(i)];
    const int n = elements();
    const double* BDSM_RESTRICT y0 = element_[kY0].data();
    const double* BDSM_RESTRICT gain = element_[kGain].data();
    const double* BDSM_RESTRICT dv = element_[kStill].data();
    double* BDSM_RESTRICT q = element_[kPlaceNow].data();
    double* BDSM_RESTRICT v = element_[kSpeedNow].data();
    double* BDSM_RESTRICT u = element_[kDrive].data();
    for (int k = 0; k < n; ++k) u[k] = e[element_row_[at(k)]];  // the force on it, for the next loop
    for (int k = 0; k < n; ++k) {
      const double v0 = v[k], v2 = v0 + fmadd(y0[k], u[k], dv[k]);
      q[k] = fmadd(h_, v0 + v2, q[k]);
      v[k] = v2;
      u[k] = gain[k] * (0.5 * (v0 + v2));
    }
    for (int k = 0; k < n; ++k) v1[element_row_[at(k)]] += v[k];
    for (int i = 0; i < rows_; ++i) {
      const double f = flow_[at(i)];
      if constexpr (Audit) {
        work_ = fmadd(T_ * e[i], 0.5 * (f + v1[i]), work_);
        gross_ = fmadd(T_ * std::fabs(e[i]), std::fmax(std::fabs(f), std::fabs(v1[i])), gross_);
      }
      move_[at(i)] = v1[i] - f;
      flow_[at(i)] = v1[i];
    }
    if constexpr (Audit)
      for (int k = 0; k < n; ++k) element_lost_ = fmadd(T_ * u[k], u[k], element_lost_);
    ++m_;
  }

  /// The tail alone, for a last block: part p's modes take in its forces and stand at its end. For every p,
  /// then settle() on one thread. The next block starts anew from there.
  template <bool Audit = false>
  void finish(int p) noexcept BDSM_NONBLOCKING {
    alignas(64) double z[kPart * B];
    if (started_) take_in<Audit>(p, z);
  }
  /// After finish(p) for every part: the state is the block's end, and audit() tells of it. The blocks that
  /// follow have the same bits as if nobody had asked.
  void settle() noexcept BDSM_NONBLOCKING {
    close_books();
    started_ = false;
    m_ = B;
  }

  /// Ends the block under way after the last push, wherever that is in the block: the modes go through the
  /// samples since its start one by one. For whoever takes the motion away in the middle of a block, on one
  /// thread, in place of finish() and settle(). O(modes rows B).
  void stop() noexcept BDSM_NONBLOCKING {
    if (started_)
      modes_now([this](int n, double q, double v, double /*lost*/) noexcept BDSM_NONBLOCKING {
        double* const c = part_columns(n / kPart) + n % kPart;
        c[board_blocks_detail::kQ * kPart] = q;
        c[board_blocks_detail::kV * kPart] = v;
      });
    started_ = false;
    m_ = B;
  }

  // -- What the last push left ------------------------------------------------------------------------------

  /// Row i's speed [m/s] after the last push (after begin(): at the block's start), its elements' in it: the
  /// bank's flow_end.
  [[nodiscard]] double flow(int i) const noexcept { return flow_[at(i)]; }
  /// By how much row i's speed changed in the last push's sample: the difference of the two flows. What hangs
  /// on the row moves by this, and so stays with it.
  [[nodiscard]] double move(int i) const noexcept { return move_[at(i)]; }
  /// Every row's move of the last push's sample, rows() of them.
  [[nodiscard]] std::span<const double> moves() const noexcept {
    return std::span<const double>(move_).first(static_cast<std::size_t>(rows_));
  }
  /// The sound at microphone j [Pa] in the last push's sample, as TwoAxisBridge::radiate gives it: the
  /// board's modes, without the high band's tail.
  [[nodiscard]] double pressure(int j) const noexcept { return pressure_[at(j)]; }
  /// Every element's drive of the last push's sample, sqrt(c) vbar [sqrt(W)]: what the high band's tail takes
  /// (ModalBank::element_drive_row).
  [[nodiscard]] std::span<const double> element_drive() const noexcept { return element_[kDrive]; }
  /// How far the speeds carried from the forces had gone from the modes' own [m/s] when these were last made
  /// anew, the largest of the rows': the rounding of 32 samples, some 3e-16 of the largest speed.
  [[nodiscard]] double correction() const noexcept { return correction_; }
  /// The books of the last whole block whose part() or finish(), and every push, were audited.
  [[nodiscard]] const BoardBlockAudit& audit() const noexcept { return audit_; }

 private:
  static constexpr auto kB = static_cast<std::size_t>(B);
  static constexpr auto kPartN = static_cast<std::size_t>(board_blocks_detail::kPart);
  static constexpr auto kChunkN = static_cast<std::size_t>(board_blocks_detail::kChunk);
  static constexpr int kTick = kControlPeriod / B;  ///< blocks in a control tick

  /// The elements' columns, a number of each kind for each element.
  enum ElementColumn : int {
    kNcq,        ///< its step, as ModalBank has it: -c_q
    kNdk,        ///< -delta
    kY0,         ///< y0
    kGain,       ///< its drive per mean speed, sqrt(c) [sqrt(kg/s)]
    kMass,       ///< [kg]
    kStiffness,  ///< [N/m]
    kPlaceNow,   ///< [m]; plain kPlace and kSpeed are a string's (block_kernels.hpp)
    kSpeedNow,   ///< [m/s]
    kStill,      ///< its free move in the sample under way [m/s]
    kDrive,      ///< its drive in the last one [sqrt(W)]
    kElementColumns
  };
  /// The sizes that a board's numbers make.
  struct Sizes {
    std::size_t parts = 0, rows = 0;
    std::size_t heard = 0;  ///< the rows and two for each microphone, filled up to a multiple of 4
  };
  /// Those of a board with so many modes, rows and microphones.
  static Sizes sizes(int modes, int rows, int mics) noexcept {
    const auto n = static_cast<std::size_t>(modes > 0 ? modes : 0);
    const auto r = static_cast<std::size_t>(rows > 0 ? rows : 0);
    const auto m = static_cast<std::size_t>(mics > 0 ? mics : 0);
    return {(n + kPartN - 1) / kPartN, r, (r + 2 * m + 3) / 4 * 4};
  }
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Part p's columns: the numbers of its modes, kind after kind.
  [[nodiscard]] double* part_columns(int p) noexcept BDSM_NONBLOCKING {
    return col_.data() + at(p) * board_blocks_detail::kColumns * kPartN;
  }
  /// The same, to read.
  [[nodiscard]] const double* part_columns(int p) const noexcept BDSM_NONBLOCKING {
    return col_.data() + at(p) * board_blocks_detail::kColumns * kPartN;
  }
  /// What the rows and the microphones have of part p's modes, row after row.
  [[nodiscard]] double* part_phi(int p) const noexcept BDSM_NONBLOCKING {
    return phi_.data() + at(p) * at(heard_) * kPartN;
  }
  /// Whether the chunk of part p that begins at its mode k goes by differences.
  [[nodiscard]] bool slow(int p, int k) const noexcept BDSM_NONBLOCKING {
    return slow_[at((p * kPart + k) / board_blocks_detail::kChunk)] != 0;
  }

  /// The coming block makes the rows' speeds anew from the modes: once a control tick, and after the state
  /// has been set from outside.
  [[nodiscard]] bool reads_anew() const noexcept BDSM_NONBLOCKING { return block_ == 0 || !known_; }
  /// The modes of part p that are worked on: all, or in the last part as many chunks as it needs.
  [[nodiscard]] int width(int p) const noexcept BDSM_NONBLOCKING { return p + 1 < parts_ ? kPart : last_; }
  /// The state is new: no block before the next one, and the rows' speeds have to be read from the modes.
  void start_anew() noexcept BDSM_NONBLOCKING {
    started_ = known_ = false;
    block_ = 0;
    m_ = B;
  }

  /// f(n, q, v, lost) for every mode n where it is after the last push: its place, its speed, and what it
  /// lost in the last sample [J] (0 at a block's start). The modes stand at the block's start; from there
  /// each goes through the samples pushed since one by one, in the bank's arithmetic.
  template <class F>
  void modes_now(F&& f) const noexcept BDSM_NONBLOCKING {
    using namespace board_blocks_detail;
    const int samples = started_ ? m_ : 0;
    alignas(64) double z[kPart * B];
    for (int p = 0; p < parts_; ++p) {
      if (samples > 0) drive<B>(part_phi(p), width(p), rows_, by_row_.data(), z);
      const double* const c = part_columns(p);
      const int modes = p + 1 < parts_ ? kPart : modes_ - p * kPart;
      for (int i = 0; i < modes; ++i) {
        const ModeCoeffs& k = mode_[at(p * kPart + i)];
        double q = c[kQ * kPart + i], v = c[kV * kPart + i], lost = 0.0;
        for (int m = 0; m < samples; ++m) lost = step_mode(k, z[m * kPart + i], q, v);
        f(p * kPart + i, q, v, lost);
      }
    }
  }
  /// One sample of mode k under the force z [N], as ModalBank takes it; what it lost [J].
  double step_mode(const ModeCoeffs& k, double z, double& q, double& v) const noexcept BDSM_NONBLOCKING {
    const double v0 = v;
    const double dv = fmadd(-k.c_q, fmadd(h_, v0, q), -k.delta * v0);
    v = v0 + fmadd(k.y0, z, dv);
    q = fmadd(h_, v0 + v, q);
    const double mean = 0.5 * (v0 + v);
    return T_ * k.damping * mean * mean;
  }

  /// The tail for part p, with z as room for the modes' forces. Audit: first the same samples one by one in
  /// the bank's arithmetic, for what they lose; then how far the tail's state is from theirs.
  template <bool Audit>
  void take_in(int p, double* z) noexcept BDSM_NONBLOCKING {
    using namespace board_blocks_detail;
    double* c = part_columns(p);
    const int modes = width(p);
    drive<B>(part_phi(p), modes, rows_, by_row_.data(), z);
    double q[kPart] = {}, v[kPart] = {};
    if constexpr (Audit) {
      double lost = 0.0;
      for (int i = 0; i < modes; ++i) {
        const ModeCoeffs& k = mode_[at(p * kPart + i)];
        q[i] = c[kQ * kPart + i], v[i] = c[kV * kPart + i];
        for (int m = 0; m < B; ++m) lost += step_mode(k, z[m * kPart + i], q[i], v[i]);
      }
      lost_[at(p)] = lost;
    }
    for (int k = 0; k < modes; k += kChunk)
      slow(p, k) ? tail<B, true>(c + k, z + k) : tail<B, false>(c + k, z + k);
    if constexpr (Audit) {
      double gap = 0.0;
      for (int i = 0; i < modes; ++i) {
        const ModeCoeffs& k = mode_[at(p * kPart + i)];
        const double dq = c[kQ * kPart + i] - q[i], dv = c[kV * kPart + i] - v[i];
        gap += 0.5 * (k.mass * dv * dv + k.stiffness * dq * dq);
      }
      gap_[at(p)] = gap;
    }
  }

  /// The books of the block whose tail is done: the spine's sums and the parts', in the order of the parts.
  void close_books() noexcept BDSM_NONBLOCKING {
    audit_ = BoardBlockAudit{};
    audit_.port_work = work_, audit_.gross_work = gross_;
    audit_.element_dissipated = audit_.dissipated = element_lost_;
    for (std::size_t p = 0; p < lost_.size(); ++p) {
      audit_.dissipated += lost_[p], audit_.state_gap += gap_[p];
      lost_[p] = gap_[p] = 0.0;
    }
    work_ = gross_ = element_lost_ = 0.0;
  }

  int modes_ = 0, rows_ = 0, mics_ = 0, parts_ = 0;
  int last_ = 0;    ///< the last part's modes, filled up to whole chunks
  int heard_ = 0;   ///< rows of the tables: rows_ and two for each microphone, filled up to a multiple of 4
  double T_ = 0.0;  ///< a sample [s]
  double h_ = 0.0;  ///< half of it
  int m_ = B;       ///< the block's next sample; B between blocks
  int block_ = 0;   ///< the next block's place in its control tick
  bool started_ = false;  ///< a block has been begun: the next part() has its forces to take in
  bool known_ = false;    ///< flow_ is the rows' speed at the block's edge
  bool ready_ = false;

  std::span<double> col_;          ///< per part: kColumns columns of kPart modes
  std::span<double> phi_;          ///< per part: heard_ rows of kPart weights
  std::span<ModeCoeffs> mode_;     ///< every mode's step, for the audit and the energy
  std::span<std::uint8_t> slow_;   ///< per chunk: by differences
  std::span<double> lag_;          ///< K(r), r = 0 .. B-1: per r and pushed row j the heard_ rows' answers
  std::span<double> by_row_;       ///< the block's forces, row by row, for the tail
  std::span<double> by_sample_;    ///< the same, sample by sample, for the spine
  std::span<double> share_;        ///< per part: heard_ rows of B free moves
  std::span<double> free_;         ///< the parts' sum of them, sample by sample: B times heard_
  std::span<double> later_;        ///< in the same order, what the block's pushes so far do in later samples
  std::span<double> anew_;         ///< per part: each row's speed at the block's start, a sum of two doubles
  std::span<double> speed_;        ///< per row: its speed as the modes make it
  std::span<double> carry_;        ///< ... what the last addition's rounding left of it
  std::span<double> still_;        ///< ... its move in this sample if nothing pushes
  std::span<double> answer_;       ///< ... what this sample's push adds
  std::span<double> move_, flow_;  ///< ... its move in the last sample and its speed, elements included
  std::span<double> pressure_;     ///< per microphone: the sound in the last sample [Pa]
  std::span<int> element_row_;     ///< per element: the row it moves with
  std::span<double> element_[kElementColumns];
  std::span<double> lost_, gap_;  ///< per part, audited: what its modes lost; the tail's distance
  double correction_ = 0.0;       ///< the last tick's largest step from the carried speeds to the modes'
  double work_ = 0.0, gross_ = 0.0, element_lost_ = 0.0;  ///< the block's books so far, audited
  BoardBlockAudit audit_;
};

}  // namespace bdsm
