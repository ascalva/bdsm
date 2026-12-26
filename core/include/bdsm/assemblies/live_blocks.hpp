#pragma once
// -- Assemblies / LiveBlocks: the live board's modes, four samples at a time and a block ahead --------------
// OBJECT:    the live board's modes below the split, stepped in blocks of four samples, while the strings on
//            its shared points are solved sample by sample: how fast every point would move if nobody pushed,
//            what the pushes of the last samples add to that, the sound at the microphones, and the board's
//            energy.
// INVARIANT: every mode goes through every push with ModalBank's own step, so its state is rounded as the
//            bank's; the points' speeds are the modes', added up in another order. No push acts late: a
//            force of sample k moves the points in sample k and in every later one. The numbers do not
//            depend on which thread runs which piece, nor on the vector width. No function of a block
//            allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_live_blocks.cpp (against the bank, sample by sample, with and without a block of
//            look-ahead; the energy balance; pieces in any order); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0012 3.1, 6.1 and Appendix A.2 (the form, and why it is no delay); live_board.hpp (bands,
//            nodes, points); board_blocks.hpp (the same idea for a board of few modes); live_blocks.cpp (the
//            tables).
//
// Why a block ahead. The live board has some 2,400 modes. Nobody pushes them but the strings, through 172
// points, and nobody asks them for more than those points' speeds. What a mode does by itself is known in
// advance, and what a push does to the points d samples later is a fixed table. So the modes need not be
// visited in every sample, and they need not be visited by the threads that solve the strings:
//
//   block        |     b - 1      |       b        |     b + 1      |
//   the points   |  pushes of b-1 |  pushes of b   |  pushes of b+1 |   sample by sample, with the strings
//   the modes    |                |  pass for b+1  |  pass for b+2  |   a block at a time, on other cores
//     take in    |                |  what b-1 left |  what b left   |
//
// The pass for block b + 1 takes the pushes of block b - 1 into the modes and reads off how the points would
// move in block b + 1 if nobody pushed from the start of block b on. What the strings do push from then on
// is added at the points, from tables (ADR-0012 A.2):
//
//   u(k) = free(k) + sum_{d = 1}^{D} M_d f(k - d) + M_0 f(k)        speeds of the points [m/s]
//
//   f(k)      the forces on the points in sample k [N]
//   M_d       what a push does to every point d samples later [m/s per N]: symmetric, the same for ever
//   D         4 to 7 in the four samples of a block, 0 to 3 without look-ahead
//
// The last term is the present sample's: the strings and the board find it together (free_moves, the solve,
// push). So every force acts at once, and the modes that hear of it later agree with what the points were
// told. On one thread look-ahead is only more work, four more tables a sample; it is worth its price when the
// pass has cores of its own.
//
// A pass. The modes go in units of up to 64 of one band. For a unit, with e the forces on the band's nodes:
//
//   prepare(b)   once for each band:  e = P^T f, for the four samples
//   unit(p)      phi = G e            the force on every mode, four samples at once
//                four steps           ModalBank's: v+ = v + (c_q', delta')(q, v) + y0 phi, q+ = q + h (v +
//                v+) nu = F (q, v)        its free speeds in the four samples that are wanted, in closed form
//                x = G^T nu           their share at the band's nodes
//   finish(b)    after a band's units: their shares added in their order, and read by the points
//   join()       free = the sum over the bands, in their order
//
// The two products with G are nearly all of it: two multiplications for each mode and node in each sample.
// G lies in panels of 12 nodes, because twelve nodes' four samples are what the registers hold; a unit's
// panels fit the nearest memory, so its weights come from farther away once for both products.
//
// The microphones hear p = sum_n ra_n (nu+ - nu) / T + rv_n (nu+ + nu) / 2 (TwoAxisBridge::radiate). That is
// one listening row's speed now less another's a sample ago, with the weights ra / T + rv / 2 and ra / T - rv
// / 2. So a microphone is two rows that nobody pushes, and M_d has two more columns for it.
//
// Rounding. A mode's state is the bank's to the last bit if it gets the same force. The points' speeds are
// sums over all modes, made anew for every block, so nothing in them can drift. (BoardBlocks carries its
// rows' speeds from sample to sample instead, which rounds less; here that would cost a tenth of the whole,
// for rounding that is no worse than the bank's as it is.)
//
// What it costs (Apple M2 Pro, one thread, us a sample; bench_live_board.cpp): COSTS.
//
// Not here: the strings, their four points each and the keys' own modes above the split (live_board.hpp);
// the solution of a sample; the threads.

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
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// The kernels
// ===========================================================================================================

namespace live_blocks_detail {

inline constexpr int kB = 4;       ///< samples in a block
inline constexpr int kUnit = 64;   ///< modes in a unit, at most
inline constexpr int kPanel = 12;  ///< nodes whose samples the registers hold
inline constexpr int kLane = 4;    ///< modes and rows are filled up to a multiple of this
inline constexpr int kStrip = 16;  ///< rows of a strip of the tables M_d, which lies together in memory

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

/// A panel's part of a unit's forces: phi[n][m] += sum_r g[n][r] e[r][m], over the panel's W nodes in their
/// order, for the unit's modes n and the samples m.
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

/// A panel's part of what a unit gives the nodes: x[r][m] += sum_n g[n][r] nu[n][m], over the modes in their
/// order.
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

/// op(r, w) for every panel of a row of `nodes` nodes (a multiple of kLane): its first node and its width.
template <class Op>
BDSM_ALWAYS_INLINE void each_panel(int nodes, Op&& op) noexcept BDSM_NONBLOCKING {
  for (int r = 0; r < nodes; r += kPanel) op(r, nodes - r < kPanel ? nodes - r : kPanel);
}
/// scatter for all panels. g: panel after panel, each [modes][its width].
inline void scatter_all(const double* g, const double* e, int nodes, int modes,
                        double* phi) noexcept BDSM_NONBLOCKING {
  each_panel(nodes, [&](int r, int w) noexcept BDSM_NONBLOCKING {
    const double* p = g + r * modes;
    if (w == kPanel)
      scatter<kPanel>(p, e + r * kB, modes, phi);
    else if (w == 8)
      scatter<8>(p, e + r * kB, modes, phi);
    else
      scatter<4>(p, e + r * kB, modes, phi);
  });
}
/// gather for all panels.
inline void gather_all(const double* g, const double* nu, int nodes, int modes,
                       double* x) noexcept BDSM_NONBLOCKING {
  each_panel(nodes, [&](int r, int w) noexcept BDSM_NONBLOCKING {
    const double* p = g + r * modes;
    if (w == kPanel)
      gather<kPanel>(p, nu, modes, x + r * kB);
    else if (w == 8)
      gather<8>(p, nu, modes, x + r * kB);
    else
      gather<4>(p, nu, modes, x + r * kB);
  });
}

/// S pushes against one strip of one table M_d: y[s][i] += sum_j k[j][i] e[s][j], over the pushed rows j in
/// their order, for the strip's kStrip rows i. Two pushes at once share what is read from the table, which
/// is most of the time.
template <int S>
inline void strip_sum(const double* BDSM_RESTRICT k, int rows, const double* const* e,
                      double* const* y) noexcept BDSM_NONBLOCKING {
  constexpr int J = kStrip / kW;
  Vec a[S][J];
  for (int s = 0; s < S; ++s)
    for (int i = 0; i < J; ++i) a[s][i] = Vec::load(y[s] + i * kW);
  const double *BDSM_RESTRICT e0 = e[0], *BDSM_RESTRICT e1 = e[S - 1];
  for (int j = 0; j < rows; ++j, k += kStrip) {
    const Vec x0 = Vec::broadcast(e0[j]);
    const Vec x1 = Vec::broadcast(e1[j]);
    BDSM_SIMD_UNROLL
    for (int i = 0; i < J; ++i) {
      const Vec w = Vec::load(k + i * kW);
      a[0][i] = simd::fmadd(w, x0, a[0][i]);
      if constexpr (S == 2) a[1][i] = simd::fmadd(w, x1, a[1][i]);
    }
  }
  for (int s = 0; s < S; ++s)
    for (int i = 0; i < J; ++i) simd::store(y[s] + i * kW, a[s][i]);
}

/// Where a unit's numbers lie.
struct Unit {
  int band = 0;            ///< its band
  int first = 0;           ///< its first mode
  int own = 0;             ///< how many of the board's modes it has
  int modes = 0;           ///< the same filled up to a multiple of kLane, with modes of zeros
  std::size_t column = 0;  ///< its columns: kColumns of `modes` numbers
  std::size_t reach = 0;   ///< its free speeds: [modes][next block, the one after it][q, v][kB]
  std::size_t weight = 0;  ///< its panels, the band's nodes and then the listening rows
  std::size_t share = 0;   ///< its share: [the band's nodes, then the listening rows][kB]
};
/// Where a band's numbers lie.
struct BandAt {
  int nodes = 0;          ///< its nodes, filled up to a multiple of kLane with nodes that nobody reads
  int unit = 0;           ///< its first unit
  int units = 0;          ///< how many it has
  std::size_t push = 0;   ///< the forces on its nodes: [nodes][kB]
  std::size_t reads = 0;  ///< which nodes the points read: [points]
  std::size_t from = 0;   ///< the same from the nodes' side: where the pushes on each node end, [nodes]
  std::uint32_t first_push = 0;  ///< and where the first node's begin
  std::size_t sum = 0;  ///< its share at the points and at the listening rows: [points, listening][kB]
};
/// A point that pushes a node, and with which weight.
struct Pushes {
  std::int32_t point = 0;
  double weight = 0.0;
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

/// The tables of the board b in blocks (live_blocks.cpp), plan time: M_d for d < lags, into
/// lag[((d * strips + s) * points + j) * kStrip + i]: the speed of row s kStrip + i, d samples after a push
/// of 1 N at point j in one sample. `heard` rows, a multiple of kStrip: the points, then the listening rows
/// (the overview), then rows of zeros. scratch: room for lag_scratch(b) numbers.
void make_lags(const LiveBoard& b, int lags, int heard, double* scratch, double* lag) noexcept;
[[nodiscard]] std::size_t lag_scratch(const LiveBoard& b) noexcept;

/// What microphone j's two listening rows hear of mode n's speed: now, and a sample ago (the overview).
struct Listening {
  double now = 0.0, before = 0.0;
};
inline Listening listening(const LiveBoard& b, int j, int n) noexcept {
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
///   4 times: free_moves(a); solve; push(e)
///
/// With look-ahead the pass for the next block may run from this block's begin() on, piece by piece on any
/// threads: for a band prepare(), then its units in any order, then finish(); after all bands join().
/// begin() needs all of it.
class LiveBlocks {
 public:
  static constexpr int kSamples = live_blocks_detail::kB;    ///< samples in a block
  static constexpr int kStrip = live_blocks_detail::kStrip;  ///< rows in a strip of the direct sums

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
  /// arena too small. Either leaves it unusable (ready() is false). O(modes nodes^2 + points^2).
  Status init(Arena& arena, const LiveBoard& b, int ahead) noexcept;

  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// How many rows can be pushed: the board's points.
  [[nodiscard]] int rows() const noexcept { return rows_; }
  [[nodiscard]] int modes() const noexcept { return modes_; }
  [[nodiscard]] int mics() const noexcept { return mics_; }
  /// How many blocks the pass runs ahead, 0 or 1.
  [[nodiscard]] int ahead() const noexcept { return ahead_; }

  // =========================================================================================================
  // The state at a block's edge
  // =========================================================================================================

  /// At rest, before a first block.
  void clear() noexcept BDSM_NONBLOCKING;
  /// Take the state of a bank with the board's modes: every mode's place and speed. The next block begins
  /// there. O(modes nodes).
  template <class T>
  void load(const ModalBank<T>& bank) noexcept {
    clear();
    for (int n = 0; n < modes_; ++n) put(n, bank.position(n), bank.velocity(n));
    speeds_from_modes();
  }
  /// Every push into the modes, on one thread, after a block's last push: the modes stand at its end, and the
  /// next block begins anew from there. Then position(), velocity() and energy() tell of now.
  void settle() noexcept BDSM_NONBLOCKING;
  /// Mode n's place [m] and speed [m/s], after settle() or before the first block.
  [[nodiscard]] double position(int n) const noexcept { return *column_of(n, live_blocks_detail::kQ); }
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

  [[nodiscard]] int bands() const noexcept { return static_cast<int>(band_.size()); }
  [[nodiscard]] int units() const noexcept { return static_cast<int>(unit_.size()); }
  /// The band of unit p. The units of a band follow each other.
  [[nodiscard]] int band_of(int p) const noexcept { return unit_[at(p)].band; }
  [[nodiscard]] int units_of_band(int b) const noexcept { return band_[at(b)].units; }
  /// Multiply-adds of unit p in a block, some: for sharing the units out.
  [[nodiscard]] int cost_of(int p) const noexcept {
    const live_blocks_detail::Unit& u = unit_[at(p)];
    return 2 * kSamples * u.modes * (band_[at(u.band)].nodes + listening_ + 8);
  }

  /// Band b's part of the pass, before its units: the forces on its nodes, in the block of pushes that the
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
  /// After band b's units: their shares together, as the points and the microphones read them.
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
    double* const s = &sum_[at(slot(next_)) * kB * at(heard_)];
    for (std::size_t i = 0; i < kB * at(heard_); ++i) s[i] = 0.0;
    double* const w = work_[slot(block_)];
    w[0] = w[1] = 0.0;
  }

  /// By how much each point's speed [m/s] changes in the block's next sample if nothing pushes in it: a[j],
  /// for the solver (ModalBank's flow_free - flow_now). rows() values. Once a sample, before push.
  void free_moves(double* a) noexcept BDSM_NONBLOCKING {
    using namespace live_blocks_detail;
    const std::size_t from = (at(slot(block_)) * kB + at(m_)) * at(heard_);
    for (std::size_t i = 0; i < at(heard_); i += at(kW))
      simd::store(&now_[i], simd::add(Vec::load(&free_[from + i]), Vec::load(&sum_[from + i])));
    for (std::size_t j = 0; j < at(rows_); ++j) a[j] = now_[j] - speed_[j];
  }

  /// The sample's forces f[j] [N] on the points: they move the points and are heard at once, and the later
  /// samples and the modes will feel them. Audit: the work they do.
  template <bool Audit = false>
  void push(const double* f) noexcept BDSM_NONBLOCKING {
    keep(f);
    // The present sample: now + M_0 f.
    const double* const e[1] = {f};
    for (int s = 0; s < strips(); ++s) {
      double* const y[1] = {&now_[at(s * kStrip)]};
      live_blocks_detail::strip_sum<1>(table(0, s), rows_, e, y);
    }
    close_sample<Audit>(f);
    for (int s = 0; s < strips(); ++s) sums(s);
    ++m_;
  }

  /// The strips of rows that the direct sums can be shared out by.
  [[nodiscard]] int strips() const noexcept { return heard_ / kStrip; }

  // -- What the last push left ------------------------------------------------------------------------------

  /// Point j's speed [m/s] after the last push (after begin() of the first block: at its start).
  [[nodiscard]] double flow(int j) const noexcept { return speed_[at(j)]; }
  /// By how much it changed in the last push's sample.
  [[nodiscard]] double move(int j) const noexcept { return move_[at(j)]; }
  /// The sound at microphone j [Pa] in the last push's sample, of the modes below the split.
  [[nodiscard]] double pressure(int j) const noexcept { return pressure_[at(j)]; }
  /// The books of the block of pushes that the last audited pass took in; zeros if it took none.
  [[nodiscard]] const LiveBlockAudit& audit() const noexcept { return audit_; }

 private:
  static constexpr std::size_t kB = live_blocks_detail::kB;
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Which of the two places a block's numbers have: they are needed for two blocks at most.
  static constexpr std::size_t slot(std::int64_t block) noexcept {
    return static_cast<std::size_t>(block & 1);
  }

  /// A unit's books.
  struct Books {
    double before = 0.0, after = 0.0, lost = 0.0;
  };
  /// The sizes that a board makes.
  struct Sizes {
    std::size_t units = 0, columns = 0, reach = 0, weights = 0, share = 0, nodes = 0;
    int listening = 0, heard = 0;
  };
  static Sizes sizes(const LiveBoard& b) noexcept;

  [[nodiscard]] const double* table(int d, int strip) const noexcept BDSM_NONBLOCKING {
    return &lag_[at(d * strips() + strip) * at(rows_) * at(kStrip)];
  }
  void fill(const LiveBoard& b, const LiveBand& x, const live_blocks_detail::Unit& u) noexcept;
  /// Where mode n's number of a column lies.
  [[nodiscard]] const double* column_of(int n, int column) const noexcept;
  void put(int n, double q, double v) noexcept;
  /// The rows' speeds as the modes have them now.
  void speeds_from_modes() noexcept BDSM_NONBLOCKING;
  /// The next block is the first one: the modes stand at its start.
  void restart() noexcept BDSM_NONBLOCKING;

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
    scatter_all(&weight_[u.weight], &node_push_[x.push], x.nodes, u.modes, phi);
    const double lost = advance<Audit>(c, u.modes, h_, phi);
    if constexpr (Audit) books_[at(p)].lost = lost, books_[at(p)].after = energy_of(u);
  }
  /// A unit's free speeds in the next block (0) or in the one after it (1), and its share of the points' and
  /// the microphones'.
  void read(const live_blocks_detail::Unit& u, std::int64_t blocks) noexcept BDSM_NONBLOCKING {
    using namespace live_blocks_detail;
    const BandAt& x = band_[at(u.band)];
    alignas(64) double nu[kUnit * live_blocks_detail::kB];
    read_ahead(&column_[u.column], &reach_[u.reach + static_cast<std::size_t>(blocks) * 2 * kB], u.modes, nu);
    share(u, x, nu);
  }
  /// What the speeds nu[n][m] of a unit's modes give its band's nodes and the listening rows.
  void share(const live_blocks_detail::Unit& u, const live_blocks_detail::BandAt& x,
             const double* nu) noexcept BDSM_NONBLOCKING {
    double* const to = &share_[u.share];
    for (std::size_t i = 0; i < at(x.nodes + listening_) * kB; ++i) to[i] = 0.0;
    const double* const g = &weight_[u.weight];
    live_blocks_detail::gather_all(g, nu, x.nodes, u.modes, to);
    live_blocks_detail::gather_all(g + x.nodes * u.modes, nu, listening_, u.modes, to + at(x.nodes) * kB);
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

  /// Keep a sample's forces, by samples for the direct sums and by points for the pass.
  void keep(const double* f) noexcept BDSM_NONBLOCKING {
    double* const s = &by_sample_[(at(slot(block_)) * kB + at(m_)) * at(rows_)];
    double* const r = &by_row_[at(slot(block_)) * at(rows_) * kB + at(m_)];
    for (std::size_t j = 0; j < at(rows_); ++j) s[j] = r[j * kB] = f[j];
  }
  /// The sample's end: now_ holds every row's speed.
  template <bool Audit>
  void close_sample(const double* f) noexcept BDSM_NONBLOCKING {
    for (int j = 0; j < mics_; ++j)
      pressure_[at(j)] = now_[at(rows_ + 2 * j)] - speed_[at(rows_ + 2 * j + 1)];
    if constexpr (Audit) {
      double* const w = work_[slot(block_)];
      for (std::size_t j = 0; j < at(rows_); ++j) {
        w[0] = fmadd(h_ * f[j], speed_[j] + now_[j], w[0]);
        w[1] = fmadd(2.0 * h_ * std::fabs(f[j]), std::fmax(std::fabs(speed_[j]), std::fabs(now_[j])), w[1]);
      }
    }
    for (std::size_t j = 0; j < at(rows_); ++j) move_[j] = now_[j] - speed_[j];
    for (std::size_t i = 0; i < at(heard_); ++i) speed_[i] = now_[i];
  }
  /// What the pushes of the block so far do in later samples, added for the rows of one strip: after push m,
  /// every product that the samples from m + 1 on still need. A push meets the table M_d in sample m + d. Two
  /// pushes that follow each other go through a table together (strip_sum), so after an even push only the
  /// next sample is served, and after an odd one all the others, for both.
  void sums(int strip) noexcept BDSM_NONBLOCKING {
    using live_blocks_detail::strip_sum;
    const int last = live_blocks_detail::kB * (1 + ahead_) - 1;  // the last sample that needs direct sums
    const auto to = [this, strip](int k) noexcept BDSM_NONBLOCKING {
      return &sum_[(at(slot(block_ + k / live_blocks_detail::kB)) * kB + at(k % live_blocks_detail::kB)) *
                       at(heard_) +
                   at(strip * kStrip)];
    };
    const auto from = [this](int m) noexcept BDSM_NONBLOCKING {
      return &by_sample_[(at(slot(block_)) * kB + at(m)) * at(rows_)];
    };
    if (m_ < last) {
      const double* const e[1] = {from(m_)};
      double* const y[1] = {to(m_ + 1)};
      strip_sum<1>(table(1, strip), rows_, e, y);
    }
    if (m_ % 2 == 0) return;
    for (int d = 2; m_ - 1 + d <= last; ++d) {
      const double* const e[2] = {from(m_ - 1), from(m_)};
      if (m_ + d <= last) {
        double* const y[2] = {to(m_ - 1 + d), to(m_ + d)};
        strip_sum<2>(table(d, strip), rows_, e, y);
      } else {
        double* const y[1] = {to(m_ - 1 + d)};
        strip_sum<1>(table(d, strip), rows_, e, y);
      }
    }
  }

  int rows_ = 0, modes_ = 0, mics_ = 0, ahead_ = 0;
  int listening_ = 0;       ///< listening rows, two for each microphone, filled up to a multiple of 4
  int heard_ = 0;           ///< the points and the listening rows, filled up to whole strips
  double h_ = 0.0;          ///< half a sample [s]
  std::int64_t next_ = 0;   ///< the block that the pass is for
  std::int64_t block_ = 0;  ///< the block whose samples are under way
  int m_ = 0;               ///< its next sample
  bool passed_ = false;     ///< the pass for block next_ is done
  bool ready_ = false;

  // The modes' side.
  std::span<live_blocks_detail::BandAt> band_;
  std::span<live_blocks_detail::Unit> unit_;
  std::span<ReadsFour> reads_;                    ///< [bands][points]: the nodes that each point reads
  std::span<live_blocks_detail::Pushes> pushes_;  ///< [bands][4 points at most]: the same, node after node
  std::span<std::uint32_t> pushes_end_;           ///< per band and node (BandAt::from): where its pushes end
  std::span<double> column_;                      ///< per unit (Unit::column)
  std::span<double> reach_;                       ///< per unit (Unit::reach)
  std::span<double> weight_;                      ///< per unit (Unit::weight)
  std::span<double> node_push_;                   ///< per band (BandAt::push)
  std::span<double> share_;                       ///< per unit (Unit::share)
  std::span<Books> books_;                        ///< per unit, audited
  std::span<double> band_sum_;                    ///< per band (BandAt::sum)
  // Both sides'.
  std::span<double> by_row_;  ///< [2 blocks][points][kB]: the pushes, for the pass
  std::span<double> free_;    ///< [2 blocks][kB][heard]: the free speeds, from the pass
  double work_[2][2] = {};    ///< per block, audited: what its pushes put in, and gross [J]
  // The samples' side.
  std::span<double> by_sample_;  ///< [2 blocks][kB][points]: the pushes, for the direct sums
  std::span<double> sum_;        ///< [2 blocks][kB][heard]: what earlier pushes do in each sample
  std::span<double> lag_;        ///< M_d (make_lags)
  std::span<double> now_;        ///< [heard]: the speeds in the sample under way
  std::span<double> speed_;      ///< [heard]: the speeds at its start
  std::span<double> move_;       ///< [points]: the last sample's change
  std::span<double> pressure_;   ///< [mics] [Pa]
  LiveBlockAudit audit_;
};

}  // namespace bdsm
