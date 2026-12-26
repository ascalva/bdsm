#pragma once
// -- Assemblies / LiveBlocks: the live board's modes, four samples at a time and a block ahead --------------
// OBJECT:    the live board's modes below the split, stepped in blocks of four samples, while the strings on
//            its rows are solved sample by sample: how fast every row would move if nobody pushed, what the
//            pushes of the last samples add to that, the sound at the microphones, and the board's energy.
// INVARIANT: every mode goes through every push with ModalBank's own step, so its state is rounded as the
//            bank's; the rows' speeds are the modes', added up in another order. No push acts late: a force
//            of sample k moves the rows in sample k and in every later one. The numbers do not depend on
//            which thread runs which piece, nor on the vector width. No function of a block allocates, locks
//            or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_live_blocks.cpp (against the bank, sample by sample, with and without a block of
//            look-ahead; the energy balance; pieces in any order); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0012 3.1, 6.1 and Appendix A.2 (the form, and why it is no delay); live_board.hpp (bands,
//            patterns, rows); la/symmetric_strips.hpp (the tables of what a push does later);
//            board_blocks.hpp (the same idea for a board of few modes); live_blocks.cpp (the tables).
//
// Why a block ahead. The live board has some 2,400 modes. Nobody pushes them but the strings, through 124
// rows, and nobody asks them for more than those rows' speeds. What a mode does by itself is known in
// advance, and what a push does to the rows d samples later is a fixed table. So the modes need not be
// visited in every sample, and they need not be visited by the threads that solve the strings:
//
//   block        |     b - 1      |       b        |     b + 1      |
//   the rows     |  pushes of b-1 |  pushes of b   |  pushes of b+1 |   sample by sample, with the strings
//   the modes    |                |  pass for b+1  |  pass for b+2  |   a block at a time, on other cores
//     take in    |                |  what b-1 left |  what b left   |
//
// The pass for block b + 1 takes the pushes of block b - 1 into the modes and reads off how the rows would
// move in block b + 1 if nobody pushed from the start of block b on. What the strings do push from then on
// is added at the rows, from tables (ADR-0012 A.2):
//
//   u(k) = free(k) + sum_{d = 1}^{D} M_d f(k - d) + M_0 f(k)        speeds of the rows [m/s]
//
//   f(k)      the forces on the rows in sample k [N]
//   M_d       what a push does to every row d samples later [m/s per N]: the same for ever, and symmetric,
//             so half of it is stored (la/symmetric_strips.hpp)
//   D         4 to 7 in the four samples of a block, 0 to 3 without look-ahead
//
// The last term is the present sample's: the strings and the board find it together (free_moves, the solve,
// push). So every force acts at once, and the modes that hear of it later agree with what the rows were told.
// On one thread look-ahead is only more work, four more tables a sample; it is worth its price when the pass
// has cores of its own.
//
// Who does the sum. The thread that solves the samples does what cannot wait, and that is little: of the up
// to seven tables only the first one, and after every other push the second. The rest are pieces (later) that
// the strings' other threads can take while the next sample is being solved. Two pushes share the reading of
// a table there, so the pieces come after every other push, a and b = a + 1:
//
//   push_now(a)   M_1 and M_2 on push a, for the samples a + 1 and a + 2
//   push_now(b)   M_1 on push b, for the sample b + 1
//   later(p)      M_2 on b, M_3, M_4, ... on both, the last one on a: for the samples from b + 2 on
//
// Both kinds of sums are kept apart until free_moves() adds them, in one order. So the bits are the same with
// one thread, which does the pieces at once (push), and with several.
//
// A pass. The modes go in units of up to 64 of one band. For a unit, with e the forces on the band's
// patterns:
//
//   prepare(b)   once for each band:  e = P^T f, for the four samples
//   unit(p)      phi = G e            the force on every mode, four samples at once
//                four steps           ModalBank's, with these forces
//                nu = F (q, v)        its free speeds in the four samples that are wanted, in closed form
//                x = G^T nu           their share in the band's patterns
//   finish(b)    after a band's units: their shares added in their order, and u_b = P x at the rows
//   join()       free = the sum over the bands, in their order
//
// The products with G are nearly all of it: two multiplications for each mode and pattern in each sample. G
// lies in panels of 12 patterns, because twelve patterns' four samples are what the registers hold; a unit's
// panels fit the nearest memory, so its weights come from farther away once for both products. P lies in the
// same panels, each with the rows that its patterns move.
//
// The microphones hear p = sum_n ra_n (nu+ - nu) / T + rv_n (nu+ + nu) / 2 (TwoAxisBridge::radiate). That is
// one listening row's speed now less another's a sample ago, with the weights ra / T + rv / 2 and
// ra / T - rv / 2. So a microphone is two rows that nobody pushes, with tables of their own beside the M_d.
//
// Rounding. A mode's state is the bank's to the last bit if it gets the same force. The rows' speeds are sums
// over all modes, made anew for every block, so nothing in them can drift. (BoardBlocks carries its rows'
// speeds from sample to sample instead, which rounds less; here that would cost a tenth of the whole, for
// rounding that is no worse than the bank's as it is.)
//
// What it costs (Apple M2 Pro, one thread, us a sample; bench_live_board.cpp): COSTS.
//
// Not here: the strings, how their ends read the rows, and the keys' own modes above the split
// (live_board.hpp); the solution of a sample; the threads.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <utility>

#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/la/symmetric_strips.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// The kernels
// ===========================================================================================================

namespace live_blocks_detail {

inline constexpr int kB = 4;                              ///< samples in a block
inline constexpr int kUnit = 64;                          ///< modes in a unit, at most
inline constexpr int kPanel = 12;                         ///< patterns whose samples the registers hold
inline constexpr int kLane = la::SymmetricStrips::kLane;  ///< everything is filled up to a multiple of 4

/// The widest vector for a block's samples, and for four neighbors of anything.
using Vec = simd::vec<double, simd::chunk_width<double, kB>()>;
inline constexpr int kW = Vec::width;
inline constexpr int kJ = kB / kW;  ///< vectors in a block's four samples

/// n filled up to a multiple of m.
constexpr int padded(int n, int m) noexcept { return (n + m - 1) / m * m; }

/// op(r, w) for the W numbers g[0], ..., g[W - 1], in their order: w(a, c) is a * g[r] + c.
template <int W, class Op>
BDSM_ALWAYS_INLINE void each_factor(const double* g, Op&& op) noexcept BDSM_NONBLOCKING {
  using F = simd::factors<Vec>;
  BDSM_SIMD_UNROLL
  for (int r = 0; r < W; r += F::count) {
    const F f = F::load(g + r);
    [&]<int... L>(std::integer_sequence<int, L...>) noexcept BDSM_NONBLOCKING {
      (op(r + L, [&f](Vec a, Vec c) noexcept BDSM_NONBLOCKING { return f.template fmadd<L>(a, c); }), ...);
    }(std::make_integer_sequence<int, F::count>{});
  }
}

/// phi[n][m] += sum_r g[n][r] e[r][m], over a panel's W patterns r in their order, for the samples m: what
/// the forces e on the patterns are for the `modes` modes n of a unit. Or, with P in the place of G, how fast
/// rows n move when the patterns do.
template <int W>
inline void scatter(const double* BDSM_RESTRICT g, const double* BDSM_RESTRICT e, int modes,
                    double* BDSM_RESTRICT phi) noexcept BDSM_NONBLOCKING {
  Vec x[W][kJ];
  BDSM_SIMD_UNROLL
  for (int r = 0; r < W; ++r)
    for (int j = 0; j < kJ; ++j) x[r][j] = Vec::load(e + r * kB + j * kW);
  for (int n = 0; n < modes; ++n, g += W, phi += kB) {
    Vec s[kJ];
    for (int j = 0; j < kJ; ++j) s[j] = Vec::load(phi + j * kW);
    each_factor<W>(g, [&](int r, auto times) noexcept BDSM_NONBLOCKING {
      for (int j = 0; j < kJ; ++j) s[j] = times(x[r][j], s[j]);
    });
    for (int j = 0; j < kJ; ++j) simd::store(phi + j * kW, s[j]);
  }
}

/// x[r][m] += sum_n g[n][r] nu[n][m], over the modes n in their order: the speeds nu of a unit's modes, as a
/// panel's W patterns r have them. Or, with P in the place of G, what forces on rows n are for the patterns.
template <int W>
inline void gather(const double* BDSM_RESTRICT g, const double* BDSM_RESTRICT nu, int modes,
                   double* BDSM_RESTRICT x) noexcept BDSM_NONBLOCKING {
  Vec s[W][kJ];
  BDSM_SIMD_UNROLL
  for (int r = 0; r < W; ++r)
    for (int j = 0; j < kJ; ++j) s[r][j] = Vec::load(x + r * kB + j * kW);
  for (int n = 0; n < modes; ++n, g += W, nu += kB) {
    Vec v[kJ];
    for (int j = 0; j < kJ; ++j) v[j] = Vec::load(nu + j * kW);
    each_factor<W>(g, [&](int r, auto times) noexcept BDSM_NONBLOCKING {
      for (int j = 0; j < kJ; ++j) s[r][j] = times(v[j], s[r][j]);
    });
  }
  BDSM_SIMD_UNROLL
  for (int r = 0; r < W; ++r)
    for (int j = 0; j < kJ; ++j) simd::store(x + r * kB + j * kW, s[r][j]);
}

/// op(p, w) for every panel of `patterns` patterns (a multiple of kLane): its first pattern and its width.
template <class Op>
BDSM_ALWAYS_INLINE void each_panel(int patterns, Op&& op) noexcept BDSM_NONBLOCKING {
  for (int p = 0; p < patterns; p += kPanel) op(p, patterns - p < kPanel ? patterns - p : kPanel);
}
/// scatter for a panel of w patterns, 4, 8 or 12.
inline void scatter(int w, const double* g, const double* e, int modes,
                    double* phi) noexcept BDSM_NONBLOCKING {
  if (w == kPanel) return scatter<kPanel>(g, e, modes, phi);
  if (w == 8) return scatter<8>(g, e, modes, phi);
  scatter<4>(g, e, modes, phi);
}
/// gather for a panel of w patterns.
inline void gather(int w, const double* g, const double* nu, int modes, double* x) noexcept BDSM_NONBLOCKING {
  if (w == kPanel) return gather<kPanel>(g, nu, modes, x);
  if (w == 8) return gather<8>(g, nu, modes, x);
  gather<4>(g, nu, modes, x);
}

/// What pushes on the rows are at the listening rows: y[l] += sum_j k[j][l] e[j], for L of them and `rows`
/// rows, a multiple of kLane. Four partial sums, over every fourth row, joined at the end: one chain of
/// additions would wait for itself.
template <int L>
inline void listen(const double* BDSM_RESTRICT k, int rows, const double* BDSM_RESTRICT e,
                   double* BDSM_RESTRICT y) noexcept BDSM_NONBLOCKING {
  constexpr int J = L / kW;
  Vec a[kLane][J];
  for (auto& x : a)
    for (Vec& z : x) z = Vec::zero();
  for (int j = 0; j < rows; j += kLane, k += kLane * L) {
    BDSM_SIMD_UNROLL
    for (int i = 0; i < kLane; ++i) {
      const Vec x = Vec::broadcast(e[j + i]);
      for (int l = 0; l < J; ++l) a[i][l] = simd::fmadd(Vec::load(k + i * L + l * kW), x, a[i][l]);
    }
  }
  for (int l = 0; l < J; ++l)
    simd::store(y + l * kW, simd::add(Vec::load(y + l * kW),
                                      simd::add(simd::add(a[0][l], a[1][l]), simd::add(a[2][l], a[3][l]))));
}

/// Where a unit's numbers lie.
struct Unit {
  int band = 0;            ///< its band
  int first = 0;           ///< its first mode
  int own = 0;             ///< how many of the board's modes it has
  int modes = 0;           ///< the same filled up to a multiple of kLane, with modes of zeros
  std::size_t column = 0;  ///< its columns: kColumns of `modes` numbers
  std::size_t reach = 0;   ///< its free speeds: [modes][next block, the one after it][q, v][kB]
  std::size_t weight = 0;  ///< its panels, the band's patterns and then the listening rows
  std::size_t share = 0;   ///< its share: [the band's patterns, then the listening rows][kB]
};
/// Where a band's numbers lie.
struct BandAt {
  int patterns = 0;       ///< its patterns, filled up to a multiple of kLane with some that move nothing
  int unit = 0;           ///< its first unit
  int units = 0;          ///< how many it has
  std::size_t panel = 0;  ///< the first of its RowPanels
  std::size_t push = 0;   ///< the forces on its patterns: [patterns][kB]
  std::size_t sum = 0;    ///< its share at the rows and at the listening rows: [rows, listening][kB]
};
/// What one panel of a band's patterns has to do with the rows: P for the rows that these patterns move.
struct RowPanel {
  int row = 0;             ///< the first of these rows
  int rows = 0;            ///< how many
  std::size_t weight = 0;  ///< their weights: [rows][the panel's width]
};

/// A unit's columns, each one number for each mode.
enum Column : int {
  kQ,       ///< place [m]
  kV,       ///< speed [m/s]
  kNcq,     ///< -c_q, the step's numbers as ModalBank has them
  kNdk,     ///< -delta
  kY0,      ///< what a unit of force does to the speed
  kLossT,   ///< T times the damping: what the mode loses in a sample per (m/s)^2 of mean speed [J s^2/m^2]
  kHalfM,   ///< half the mass, for the energy
  kHalfK,   ///< half the stiffness
  kColumns  ///< how many there are
};
/// Numbers of a mode's free speeds: two blocks of kB samples, each per place and per speed.
inline constexpr int kReach = 2 * 2 * kB;

/// A unit's modes through one block of forces phi[n][m], ModalBank's step for every sample: v+ = v + (y0 phi
/// + (-c_q (q + h v) - delta v)), q+ = q + h (v + v+). Audit: returns what they lost [J].
template <bool Audit>
inline double advance(double* BDSM_RESTRICT c, int modes, double h,
                      const double* BDSM_RESTRICT phi) noexcept BDSM_NONBLOCKING {
  const Vec half = Vec::broadcast(h);
  // The forces turned round, sample by sample, for a loop over neighboring modes.
  alignas(64) double u[kB][kUnit];
  for (int n = 0; n < modes; ++n)
    for (int m = 0; m < kB; ++m) u[m][n] = phi[n * kB + m];
  Vec lost[kLane / kW];
  for (Vec& x : lost) x = Vec::zero();
  constexpr int kTile = 2 * kLane;  // modes that keep the units busy; the last ones may be half of it
  const auto tile = [&]<int N>(int n, std::integral_constant<int, N>) noexcept BDSM_NONBLOCKING {
    constexpr int J = N / kW;
    const auto col = [&](int k, int j) noexcept BDSM_NONBLOCKING {
      return Vec::load(c + k * modes + n + j * kW);
    };
    Vec q[J], v[J], ncq[J], ndk[J], y0[J];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j)
      q[j] = col(kQ, j), v[j] = col(kV, j), ncq[j] = col(kNcq, j), ndk[j] = col(kNdk, j), y0[j] = col(kY0, j);
    BDSM_SIMD_UNROLL
    for (int m = 0; m < kB; ++m) {
      BDSM_SIMD_UNROLL
      for (int j = 0; j < J; ++j) {
        const Vec dv = simd::fmadd(ncq[j], simd::fmadd(half, v[j], q[j]), simd::mul(ndk[j], v[j]));
        const Vec v1 = simd::add(v[j], simd::fmadd(y0[j], Vec::load(u[m] + n + j * kW), dv));
        const Vec twice = simd::add(v[j], v1);
        q[j] = simd::fmadd(half, twice, q[j]);
        v[j] = v1;
        if constexpr (Audit) {
          const Vec mean = simd::mul(Vec::broadcast(0.5), twice);
          Vec& to = lost[j % (kLane / kW)];
          to = simd::fmadd(simd::mul(col(kLossT, j), mean), mean, to);
        }
      }
    }
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      simd::store(c + kQ * modes + n + j * kW, q[j]);
      simd::store(c + kV * modes + n + j * kW, v[j]);
    }
  };
  int n = 0;
  for (; n + kTile <= modes; n += kTile) tile(n, std::integral_constant<int, kTile>{});
  if (n < modes) tile(n, std::integral_constant<int, kLane>{});
  return Audit ? simd::reduce_tree(lost) : 0.0;
}

/// A unit's free speeds nu[n][m] in the four samples of a block: f per place and per speed, from the state.
inline void read_ahead(const double* BDSM_RESTRICT c, const double* BDSM_RESTRICT f, int modes,
                       double* BDSM_RESTRICT nu) noexcept BDSM_NONBLOCKING {
  const double *q = c + kQ * modes, *v = c + kV * modes;
  for (int n = 0; n < modes; ++n, f += kReach, nu += kB) {
    const Vec x = Vec::broadcast(q[n]), y = Vec::broadcast(v[n]);
    for (int j = 0; j < kJ; ++j)
      simd::store(nu + j * kW,
                  simd::fmadd(Vec::load(f + j * kW), x, simd::mul(Vec::load(f + kB + j * kW), y)));
  }
}

/// The tables of the board b in blocks (live_blocks.cpp), plan time, for lags d < lags: M_d, the speed of a
/// row d samples after a push of 1 N on another in one sample, into lag + d * the strips' numbers(); and the
/// same for the listening rows (the overview), into heard[(d * rows + j) * listening + l], for a push on row
/// j. `rows`: the strips' rows. scratch: room for lag_scratch(b) numbers.
void make_lags(const LiveBoard& b, int lags, const la::SymmetricStrips& strips, int listening,
               double* scratch, double* lag, double* heard) noexcept;
/// The numbers of scratch that make_lags() works in.
[[nodiscard]] std::size_t lag_scratch(const LiveBoard& b) noexcept;

/// What a microphone's two listening rows hear of a mode's speed (the overview).
struct Listening {
  double now = 0.0;     ///< the first row, of the speed after the sample
  double before = 0.0;  ///< the second, of the speed before it
};
/// ... of mode n at microphone j of board b.
inline Listening listening_to(const LiveBoard& b, int j, int n) noexcept {
  const double a = b.mic_acceleration(j, n) * b.fs(), v = 0.5 * b.mic_velocity(j, n);
  return {a + v, a - v};
}

}  // namespace live_blocks_detail

// ===========================================================================================================
// The board
// ===========================================================================================================

/// The books of one block of pushes [J] (audited passes and pushes): after = before + port_work - dissipated,
/// but for rounding.
struct LiveBlockAudit {
  double port_work = 0.0;   ///< what the pushes put in, T sum f (u + u+) / 2
  double dissipated = 0.0;  ///< what the modes lost
  double before = 0.0;      ///< the modes' energy at the block's start
  double after = 0.0;       ///< ... and at its end
  double gross_work = 0.0;  ///< the scale for rounding: T sum |f| max(|u|, |u+|)
};

/// The live board's modes in blocks of four samples (the file's overview). Built from a LiveBoard at plan
/// time; it owns no memory. The order of calls on one thread, for each block:
///
///   pass()                               prepare, units and finish for every band, join
///   begin()
///   4 times: free_moves(a); solve; push(f)
///
/// With look-ahead the pass for the next block may run from this block's begin() on, piece by piece on any
/// threads: for a band prepare(), then its units in any order, then finish(); after all bands join().
/// begin() needs all of it.
class LiveBlocks {
 public:
  static constexpr int kSamples = live_blocks_detail::kB;  ///< samples in a block

  LiveBlocks() noexcept = default;
  LiveBlocks(const LiveBlocks&) = delete;
  LiveBlocks& operator=(const LiveBlocks&) = delete;

  // =========================================================================================================
  // Building (plan time)
  // =========================================================================================================

  /// The arena bytes that init() takes for board b; 0 if b is not ready() or ahead is not 0 or 1.
  [[nodiscard]] static std::size_t required_bytes(const LiveBoard& b, int ahead) noexcept;
  /// Build the blocks of board b, at rest. ahead: how many blocks the pass runs ahead of the samples, 0 or 1
  /// (the overview). invalid_argument for another number or a board that is not ready(); out_of_memory for an
  /// arena too small. Either leaves it unusable (ready() is false). O((modes + rows) patterns^2 + rows^2
  /// patterns) for every lag and band.
  Status init(Arena& arena, const LiveBoard& b, int ahead) noexcept;

  /// init() has succeeded (and no later one failed).
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// How many rows can be pushed.
  [[nodiscard]] int rows() const noexcept { return rows_; }
  /// How many modes.
  [[nodiscard]] int modes() const noexcept { return modes_; }
  /// How many microphones.
  [[nodiscard]] int mics() const noexcept { return mics_; }
  /// How many blocks the pass runs ahead, 0 or 1.
  [[nodiscard]] int ahead() const noexcept { return ahead_; }

  // =========================================================================================================
  // The state at a block's edge
  // =========================================================================================================

  /// At rest, before a first block.
  void clear() noexcept BDSM_NONBLOCKING;
  /// Take the state of a bank with the board's modes: every mode's place and speed. The next block begins
  /// there. O(modes patterns).
  template <class T>
  void load(const ModalBank<T>& bank) noexcept {
    clear();
    for (int n = 0; n < modes_; ++n) put(n, bank.position(n), bank.velocity(n));
    speeds_from_modes();
  }
  /// Every push into the modes, on one thread, after a block's last push: the modes stand at its end, and the
  /// next block begins anew from there. Then position(), velocity() and energy() tell of now.
  void settle() noexcept BDSM_NONBLOCKING;
  /// Mode n's place [m], after settle() or before the first block.
  [[nodiscard]] double position(int n) const noexcept { return *column_of(n, live_blocks_detail::kQ); }
  /// ... and its speed [m/s].
  [[nodiscard]] double velocity(int n) const noexcept { return *column_of(n, live_blocks_detail::kV); }
  /// The modes' energy [J] there. O(modes).
  [[nodiscard]] double energy() const noexcept {
    double e = 0.0;
    for (const live_blocks_detail::Unit& u : unit_) e += energy_of(u);
    return e;
  }

  // =========================================================================================================
  // The modes' side: the pass for the next block
  // =========================================================================================================

  /// How many bands of modes.
  [[nodiscard]] int bands() const noexcept { return static_cast<int>(band_.size()); }
  /// How many units, all bands together.
  [[nodiscard]] int units() const noexcept { return static_cast<int>(unit_.size()); }
  /// The band of unit p. The units of a band follow each other.
  [[nodiscard]] int band_of(int p) const noexcept { return unit_[at(p)].band; }
  /// How many units band b has.
  [[nodiscard]] int units_of_band(int b) const noexcept { return band_[at(b)].units; }
  /// Multiply-adds of unit p in a block, some: for sharing the units out.
  [[nodiscard]] int cost_of(int p) const noexcept {
    const live_blocks_detail::Unit& u = unit_[at(p)];
    return 2 * kSamples * u.modes * (band_[at(u.band)].patterns + listening_ + 8);
  }
  /// The same of band b's prepare() and finish() together.
  [[nodiscard]] int cost_of_band(int b) const noexcept;

  /// Band b's part of the pass, before its units: the forces on its patterns, in the block of pushes that the
  /// pass takes in.
  void prepare(int b) noexcept BDSM_NONBLOCKING {
    if (next_ > ahead_) prepare(b, slot(next_ - 1 - ahead_));
  }
  /// Unit p of the pass (the overview). Audit: also its modes' energy before and after, and what they lost.
  template <bool Audit = false>
  void unit(int p) noexcept BDSM_NONBLOCKING {
    const live_blocks_detail::Unit& u = unit_[at(p)];
    if (next_ > ahead_)
      take<Audit>(p);
    else if constexpr (Audit)
      books_[at(p)] = Books{};
    read(u, next_ < ahead_ ? next_ : ahead_);
  }
  /// After band b's units: their shares together, as the rows and the microphones have them.
  void finish(int b) noexcept BDSM_NONBLOCKING;
  /// The end of the pass, after every band.
  void join() noexcept BDSM_NONBLOCKING;
  /// The whole pass, on one thread. Audit: then audit() has the books of what it took in.
  template <bool Audit = false>
  void pass() noexcept BDSM_NONBLOCKING {
    for (int b = 0; b < bands(); ++b) {
      prepare(b);
      const live_blocks_detail::BandAt& x = band_[at(b)];
      for (int p = x.unit; p < x.unit + x.units; ++p) unit<Audit>(p);
      finish(b);
    }
    join();
    if constexpr (Audit) close_books();
  }
  /// After join() of a pass whose units were audited: their books together, for audit().
  void close_books() noexcept BDSM_NONBLOCKING;

  // =========================================================================================================
  // The samples' side
  // =========================================================================================================

  /// The block whose pass is done begins; the pass for the one after it may (with look-ahead).
  void begin() noexcept BDSM_NONBLOCKING {
    block_ = next_++;
    passed_ = false;
    m_ = 0;
    // The sums that the block's pushes will add to from now on: with look-ahead the next block's, whose
    // place the last one had.
    for (std::span<double> sums : {soon_, later_}) {
      double* const s = &sums[slot(next_) * kB * pending_];
      for (std::size_t i = 0; i < kB * pending_; ++i) s[i] = 0.0;
    }
    double* const w = work_[slot(block_)];
    w[0] = w[1] = 0.0;
  }

  /// By how much each row's speed [m/s] changes in the block's next sample if nothing pushes in it: a[j],
  /// for the solver (ModalBank's flow_free - flow_now). rows() values. Once a sample, before push.
  void free_moves(double* a) noexcept BDSM_NONBLOCKING {
    const double* const f = &free_[(slot(block_) * kB + at(m_)) * heard_];
    for (std::size_t i = 0; i < heard_; ++i) now_[i] = f[i];
    for (std::span<double> sums : {soon_, later_}) {
      const double* const s = sums_at(sums, block_, m_);
      strips_.finish(s, now_.data());
      for (std::size_t l = 0; l < at(listening_); ++l) now_[filled() + l] += s[strips_.answers() + l];
    }
    for (std::size_t j = 0; j < at(rows_); ++j) a[j] = now_[j] - speed_[j];
  }

  /// The sample's forces f[j] [N] on the rows: they move the rows and are heard at once, and the later
  /// samples and the modes will feel them. All of it on this thread. Audit: the work they do.
  template <bool Audit = false>
  void push(const double* f) noexcept BDSM_NONBLOCKING {
    if (!push_now<Audit>(f)) return;
    for (int p = 0; p < later_pieces(); ++p) later(p);
  }
  /// The same but for what can wait and what other threads can do (the overview). True after every other
  /// push: then later(p) has to be done for every piece p, by any thread, in any order, before the
  /// free_moves() after the next one.
  template <bool Audit = false>
  bool push_now(const double* f) noexcept BDSM_NONBLOCKING {
    keep(f);
    // The present sample: now + M_0 f.
    const double* const e = pushes_at(block_, m_);
    for (double& x : answer_) x = 0.0;
    each_strip(0, e, answer_.data());
    strips_.finish(answer_.data(), now_.data());
    hear(0, e, now_.data() + filled());
    close_sample<Audit>(f);
    // The next sample; and after the first push of a pair the one behind it, for which the pair's pieces
    // would come too late.
    for (int d = 1; d <= 2 - m_ % 2 && m_ + d <= last_direct(); ++d) {
      double* const y = sums_at(soon_, block_, m_ + d);
      each_strip(d, e, y);
      hear(d, e, y + strips_.answers());
    }
    const bool pieces = m_ % 2 == 1 && m_ + 2 <= last_direct();
    if (pieces) pair_block_ = block_, pair_ = m_ - 1;
    ++m_;
    return pieces;
  }
  /// How many pieces later() comes in: one for each strip of the tables, and one for the listening rows.
  [[nodiscard]] int later_pieces() const noexcept BDSM_NONBLOCKING {
    return strips_.strips() + (listening_ > 0 ? 1 : 0);
  }
  /// Numbers of a table that piece p reads: for sharing the pieces out.
  [[nodiscard]] int cost_of_later(int p) const noexcept {
    return p < strips_.strips() ? strips_.cost_of(p) : strips_.rows() * listening_;
  }
  /// Piece p of what the last pair of pushes does from the next sample but one on. Both go through a table
  /// together, which shares the reading; only the first table is the later push's alone, and the last one the
  /// earlier push's.
  void later(int p) noexcept BDSM_NONBLOCKING {
    const int a = pair_, b = pair_ + 1, last = last_direct();
    later_of(p, 2, b);
    for (int d = 3; b + d <= last; ++d) {
      if (p == strips_.strips()) {
        later_of(p, d, a), later_of(p, d, b);
        continue;
      }
      const double* const e[2] = {pushes_at(pair_block_, a), pushes_at(pair_block_, b)};
      double* const y[2] = {sums_at(later_, pair_block_, a + d), sums_at(later_, pair_block_, b + d)};
      strips_.add<2>(p, table(d), e, y);
    }
    later_of(p, last - a, a);
  }

  // -- What the last push left ------------------------------------------------------------------------------

  /// Row j's speed [m/s] after the last push (after begin() of the first block: at its start).
  [[nodiscard]] double flow(int j) const noexcept { return speed_[at(j)]; }
  /// By how much it changed in the last push's sample.
  [[nodiscard]] double move(int j) const noexcept { return move_[at(j)]; }
  /// The sound at microphone j [Pa] in the last push's sample, of the modes below the split.
  [[nodiscard]] double pressure(int j) const noexcept { return pressure_[at(j)]; }
  /// The books of the block of pushes that the last audited pass took in; zeros if it took none.
  [[nodiscard]] const LiveBlockAudit& audit() const noexcept { return audit_; }

 private:
  static constexpr std::size_t kB = live_blocks_detail::kB;  ///< samples in a block, as a size
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Which of the two places a block's numbers have: they are needed for two blocks at most.
  static constexpr std::size_t slot(std::int64_t block) noexcept {
    return static_cast<std::size_t>(block & 1);
  }

  /// A unit's books of one block [J].
  struct Books {
    double before = 0.0;  ///< its modes' energy at the block's start
    double after = 0.0;   ///< and at its end
    double lost = 0.0;    ///< what they lost in between
  };

  // -- Building ---------------------------------------------------------------------------------------------

  /// How much of everything a board makes.
  struct Sizes {
    la::SymmetricStrips strips;   ///< the tables' and the products' layout
    int listening = 0;            ///< listening rows, filled up
    std::size_t rows = 0;         ///< rows, filled up
    std::size_t mics = 0;         ///< microphones
    std::size_t lags = 0;         ///< tables M_d
    std::size_t bands = 0;        ///< bands of modes
    std::size_t patterns = 0;     ///< filled up, over all bands
    std::size_t panels = 0;       ///< RowPanels
    std::size_t row_weights = 0;  ///< numbers in them
    std::size_t units = 0;        ///< units of modes
    std::size_t columns = 0;      ///< numbers in their columns
    std::size_t reach = 0;        ///< numbers of their free speeds
    std::size_t weights = 0;      ///< numbers in their panels
    std::size_t share = 0;        ///< numbers of their shares
    std::size_t scratch = 0;      ///< make_lags()'s

    /// The rows and the listening rows, filled up.
    [[nodiscard]] std::size_t heard() const noexcept { return rows + at(listening); }
    /// What one sample's sums take, in either array (sums_at).
    [[nodiscard]] std::size_t pending() const noexcept { return strips.answers() + at(listening); }
  };
  /// The sizes of a ready board with `ahead` blocks of look-ahead.
  static Sizes sizes(const LiveBoard& b, int ahead) noexcept;
  /// op(array, how many) for every array of the blocks: required_bytes() counts them, init() takes them.
  template <class Op>
  void each_array(const Sizes& z, Op&& op) noexcept {
    // The modes: bands and units, their tables, their state.
    op(band_, z.bands), op(row_panel_, z.panels), op(row_weight_, z.row_weights);
    op(unit_, z.units), op(column_, z.columns), op(reach_, z.reach), op(weight_, z.weights);
    // What a pass leaves on its way.
    op(pattern_push_, z.patterns * kB), op(share_, z.share), op(band_sum_, z.bands * z.heard() * kB);
    op(books_, z.units);
    // What both sides exchange: two blocks of pushes, two of free speeds.
    op(by_row_, 2 * z.rows * kB), op(free_, 2 * kB * z.heard());
    // The samples' side.
    op(by_sample_, 2 * kB * z.rows), op(answer_, z.strips.answers());
    op(soon_, 2 * kB * z.pending()), op(later_, 2 * kB * z.pending());
    op(lag_, z.lags * z.strips.numbers()), op(heard_lag_, z.lags * z.rows * at(z.listening));
    op(now_, z.heard()), op(speed_, z.heard()), op(move_, z.rows), op(pressure_, z.mics);
    op(scratch_, z.scratch);
  }
  /// Where the numbers of the next unit and the next panel go.
  struct Next {
    live_blocks_detail::Unit unit;  ///< the unit's places
    std::size_t units = 0;          ///< units so far
    std::size_t panels = 0;         ///< panels so far
    std::size_t row_weights = 0;    ///< numbers in them
    std::size_t patterns = 0;       ///< patterns so far
  };
  /// The places of band i and of its units, its rows' weights, and everything that its modes need.
  void lay_out(const LiveBoard& b, int i, Next& next) noexcept;
  /// Unit u's columns, free speeds and panels, for its modes of band x.
  void fill(const LiveBoard& b, const LiveBand& x, const live_blocks_detail::Unit& u) noexcept;

  // -- Where things are -------------------------------------------------------------------------------------

  /// The rows filled up to a multiple of four: where the listening rows begin.
  [[nodiscard]] std::size_t filled() const noexcept BDSM_NONBLOCKING { return at(strips_.rows()); }
  /// The table M_d.
  [[nodiscard]] const double* table(int d) const noexcept BDSM_NONBLOCKING {
    return &lag_[at(d) * strips_.numbers()];
  }
  /// The pushes of sample m of a block, every row's.
  [[nodiscard]] const double* pushes_at(std::int64_t block, int m) const noexcept BDSM_NONBLOCKING {
    return &by_sample_[(slot(block) * kB + at(m)) * filled()];
  }
  /// In soon_ or later_, what earlier pushes do in sample k from a block's start on, k < 2 kB: a product
  /// under way (SymmetricStrips::answers()), then the listening rows'.
  [[nodiscard]] double* sums_at(std::span<double> sums, std::int64_t block,
                                int k) const noexcept BDSM_NONBLOCKING {
    const std::size_t b = slot(block + k / live_blocks_detail::kB), m = at(k % live_blocks_detail::kB);
    return &sums[(b * kB + m) * pending_];
  }
  /// The last sample, from a block's start on, that a push of this block reaches directly; for those behind
  /// it the modes speak.
  [[nodiscard]] int last_direct() const noexcept BDSM_NONBLOCKING {
    return live_blocks_detail::kB * (1 + ahead_) - 1;
  }
  /// Where mode n's number of a column lies.
  [[nodiscard]] const double* column_of(int n, int column) const noexcept;

  // -- The state --------------------------------------------------------------------------------------------

  /// Give mode n the place q and the speed v.
  void put(int n, double q, double v) noexcept;
  /// The rows' speeds as the modes have them now.
  void speeds_from_modes() noexcept BDSM_NONBLOCKING;
  /// The next block is the first one: the modes stand at its start.
  void restart() noexcept BDSM_NONBLOCKING;

  // -- The modes' side --------------------------------------------------------------------------------------

  /// prepare(b) with the pushes in place `from` (slot).
  void prepare(int b, std::size_t from) noexcept BDSM_NONBLOCKING;
  /// Unit p's modes through the block of pushes that prepare() has made ready.
  template <bool Audit>
  void take(int p) noexcept BDSM_NONBLOCKING {
    using namespace live_blocks_detail;
    const Unit& u = unit_[at(p)];
    const BandAt& x = band_[at(u.band)];
    double* const c = &column_[u.column];
    if constexpr (Audit) books_[at(p)].before = energy_of(u);
    alignas(64) double phi[kUnit * live_blocks_detail::kB];
    for (int i = 0; i < u.modes * live_blocks_detail::kB; ++i) phi[i] = 0.0;
    const double *const g = &weight_[u.weight], *const e = &pattern_push_[x.push];
    each_panel(x.patterns, [&](int r, int w) noexcept BDSM_NONBLOCKING {
      scatter(w, g + r * u.modes, e + r * live_blocks_detail::kB, u.modes, phi);
    });
    const double lost = advance<Audit>(c, u.modes, h_, phi);
    if constexpr (Audit) books_[at(p)].lost = lost, books_[at(p)].after = energy_of(u);
  }
  /// A unit's free speeds in the next block (0) or in the one after it (1), and its share of the rows' and
  /// the microphones'.
  void read(const live_blocks_detail::Unit& u, std::int64_t blocks) noexcept BDSM_NONBLOCKING {
    using namespace live_blocks_detail;
    alignas(64) double nu[kUnit * live_blocks_detail::kB];
    read_ahead(&column_[u.column], &reach_[u.reach + static_cast<std::size_t>(blocks) * 2 * kB], u.modes, nu);
    share(u, nu);
  }
  /// What the speeds nu[n][m] of a unit's modes are in its band's patterns and at the listening rows.
  void share(const live_blocks_detail::Unit& u, const double* nu) noexcept BDSM_NONBLOCKING {
    using namespace live_blocks_detail;
    const int patterns = band_[at(u.band)].patterns;
    double* const to = &share_[u.share];
    for (std::size_t i = 0; i < at(patterns + listening_) * kB; ++i) to[i] = 0.0;
    const double* const g = &weight_[u.weight];
    const auto panel = [&](int first) noexcept BDSM_NONBLOCKING {
      return [&, first](int r, int w) noexcept BDSM_NONBLOCKING {
        gather(w, g + (first + r) * u.modes, nu, u.modes, to + (first + r) * live_blocks_detail::kB);
      };
    };
    each_panel(patterns, panel(0));
    each_panel(listening_, panel(patterns));
  }
  /// The energy of a unit's modes [J].
  [[nodiscard]] double energy_of(const live_blocks_detail::Unit& u) const noexcept BDSM_NONBLOCKING {
    using namespace live_blocks_detail;
    const double* c = &column_[u.column];
    double e = 0.0;
    for (int n = 0; n < u.modes; ++n) {
      const double q = c[kQ * u.modes + n], v = c[kV * u.modes + n];
      e += c[kHalfM * u.modes + n] * v * v + c[kHalfK * u.modes + n] * q * q;
    }
    return e;
  }

  // -- The samples' side ------------------------------------------------------------------------------------

  /// Keep a sample's forces, by samples for the direct sums and by rows for the pass.
  void keep(const double* f) noexcept BDSM_NONBLOCKING {
    double* const s = &by_sample_[(slot(block_) * kB + at(m_)) * filled()];
    double* const r = &by_row_[slot(block_) * filled() * kB + at(m_)];
    for (std::size_t j = 0; j < at(rows_); ++j) s[j] = r[j * kB] = f[j];
  }
  /// What the pushes e are at the listening rows d samples later, added to y.
  void hear(int d, const double* e, double* y) const noexcept BDSM_NONBLOCKING {
    const double* const k = heard_lag_.data() + at(d) * filled() * at(listening_);
    if (listening_ == 4) live_blocks_detail::listen<4>(k, strips_.rows(), e, y);
    if (listening_ == 8) live_blocks_detail::listen<8>(k, strips_.rows(), e, y);
  }
  /// The sample's end: now_ holds every row's speed.
  template <bool Audit>
  void close_sample(const double* f) noexcept BDSM_NONBLOCKING {
    for (std::size_t j = 0; j < at(mics_); ++j)
      pressure_[j] = now_[filled() + 2 * j] - speed_[filled() + 2 * j + 1];
    if constexpr (Audit) {
      double* const w = work_[slot(block_)];
      for (std::size_t j = 0; j < at(rows_); ++j) {
        w[0] = fmadd(h_ * f[j], speed_[j] + now_[j], w[0]);
        w[1] = fmadd(2.0 * h_ * std::fabs(f[j]), std::fmax(std::fabs(speed_[j]), std::fabs(now_[j])), w[1]);
      }
    }
    for (std::size_t j = 0; j < at(rows_); ++j) move_[j] = now_[j] - speed_[j];
    for (std::size_t i = 0; i < heard_; ++i) speed_[i] = now_[i];
  }
  /// y += M_d e, strip by strip.
  void each_strip(int d, const double* e, double* y) const noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < strips_.strips(); ++s) strips_.add<1>(s, table(d), &e, &y);
  }
  /// Piece p of what push m of the pair's block does d samples later.
  void later_of(int p, int d, int m) noexcept BDSM_NONBLOCKING {
    const double* const e = pushes_at(pair_block_, m);
    double* const y = sums_at(later_, pair_block_, m + d);
    if (p < strips_.strips())
      strips_.add<1>(p, table(d), &e, &y);
    else
      hear(d, e, y + strips_.answers());
  }

  int rows_ = 0, modes_ = 0, mics_ = 0, ahead_ = 0;
  int listening_ = 0;            ///< listening rows, two for each microphone, filled up to 0, 4 or 8
  la::SymmetricStrips strips_;   ///< the tables' and the products' layout
  std::size_t heard_ = 0;        ///< the rows filled up, and the listening rows
  std::size_t pending_ = 0;      ///< what one sample's sums take (sums_at)
  double h_ = 0.0;               ///< half a sample [s]
  std::int64_t next_ = 0;        ///< the block that the pass is for
  std::int64_t block_ = 0;       ///< the block whose samples are under way
  int m_ = 0;                    ///< its next sample
  std::int64_t pair_block_ = 0;  ///< of the last pair of pushes: their block
  int pair_ = 0;                 ///< and the first one's sample
  bool passed_ = false;          ///< the pass for block next_ is done
  bool ready_ = false;

  // The modes' side.
  std::span<live_blocks_detail::BandAt> band_;
  std::span<live_blocks_detail::Unit> unit_;
  std::span<live_blocks_detail::RowPanel> row_panel_;  ///< band after band (BandAt::panel)
  std::span<double> row_weight_;                       ///< per panel (RowPanel::weight): P
  std::span<double> column_;                           ///< per unit (Unit::column)
  std::span<double> reach_;                            ///< per unit (Unit::reach)
  std::span<double> weight_;                           ///< per unit (Unit::weight): G
  std::span<double> pattern_push_;                     ///< per band (BandAt::push)
  std::span<double> share_;                            ///< per unit (Unit::share)
  std::span<Books> books_;                             ///< per unit, audited
  std::span<double> band_sum_;                         ///< per band (BandAt::sum)
  // Both sides'.
  std::span<double> by_row_;  ///< [2 blocks][rows][kB]: the pushes, for the pass
  std::span<double> free_;    ///< [2 blocks][kB][heard]: the free speeds, from the pass
  double work_[2][2] = {};    ///< per block, audited: what its pushes put in, and gross [J]
  // The samples' side.
  std::span<double> by_sample_;  ///< [2 blocks][kB][rows]: the pushes, for the direct sums
  /// [2 blocks][kB][pending]: what the last push or two do in each sample, from push_now(), ...
  std::span<double> soon_;
  std::span<double> later_;      ///< ... and what the pushes before them do, from later()
  std::span<double> answer_;     ///< the present sample's product with M_0
  std::span<double> lag_;        ///< M_d, one after the other
  std::span<double> heard_lag_;  ///< the same for the listening rows: [lags][rows][listening]
  std::span<double> now_;        ///< [heard]: the speeds in the sample under way
  std::span<double> speed_;      ///< [heard]: the speeds at its start
  std::span<double> move_;       ///< [rows]: the last sample's change
  std::span<double> pressure_;   ///< [mics] [Pa]
  LiveBlockAudit audit_;         ///< see audit()
  std::span<double> scratch_;    ///< for init() alone
};

}  // namespace bdsm
