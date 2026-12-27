#pragma once
// -- Junctions / PairDamper: a string under a felt that moves, both of its directions at once ---------------
// OBJECT:    the numbers of one string on which a damper's felt lies at one or two points, and the loops that
//            take it through a block of B samples of K small steps each: press(), in which all partials go
//            in step and the felt's pull is worked out anew in every small step, for both directions of the
//            string's motion together; and four ways to take in what the bridge did in the block.
// INVARIANT: press() is the engine's own string under its dashpot (cb_string.hpp at the host's rate, or a
//            sub-stepped key's fast string) on a row that keeps its speed, or moves as press() is told,
//            exactly in exact arithmetic, for any strength c >= 0 of the felt that is constant over the
//            block; with take_rested() likewise for a felt at its resting strength and moves that become
//            known only afterwards; the felt only takes energy; the two directions never mix; two strings
//            taken together have the bits of one after the other, and the build's registers those of the
//            scalar reference (simd::ref); the audio-path functions never allocate, lock or call the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  test: test_pair_damper.cpp (against the step in 32 digits; the way out by itself; its rounding
//            against that of the engine's string; beside the engine's piano; the energy; the bits; refusals);
//            test_simd.cpp (the products by a coefficient, the sums with their rests); structural (the
//            audio path is const: an object holds coefficients, and the motion belongs to the caller);
//            static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the compiler has it.
// SEE:       block_damper.hpp (the same string by sums over time, which is cheaper while the felt rests, and
//            from which this one takes its numbers); ADR-0017 3.3 and A.2 (dampers in blocks); cb_string.hpp
//            ("The dashpot", "A pair"); resonators/pair_state.hpp (how the motion lies in memory);
//            src/junctions/pair_damper.cpp (the tables' maker); la/dd.hpp (the 32 digits).
//
// The knot. A damper resists the string's motion under it. How hard its felt pulls in a small step follows
// from how all partials move, and how each of them moves on follows from the pull. block_damper.hpp unties
// this with sums over time: what the felt would hear of the string alone, worked out for the whole block, and
// then the felt's answer to it, a row of numbers that belongs to one strength of the felt. While the felt
// rests, that is cheap. But when the pedal moves, every damper has a new strength at each control tick, all
// rows have to be made anew, and all of it happens twice, once for each direction of the string.
//
// Here the knot is cut in the plain way: all partials take one small step, then the pull is worked out for
// the next. A new strength costs nothing then, it is one number for each point of the felt. The engine's own
// strings go this way too, sample by sample through the whole piano, and spend their time on fetching the
// partials again and again (block_kernels.hpp, "Why blocks"). A block fetches a string once and keeps it in
// the nearest memory for its 16 or 32 samples. What is left is arithmetic, and three things make it
// little: a small step in few operations, a pull that needs few sums, and both directions in one register.
//
// The small step in two numbers. Let q and v be a partial's place and its speed as seen from the string's
// end, h half a small step, w_p the partial's weight at point p of the felt, and e_p the felt's pull there.
// The bank's step (ADR-0001 2.1) reads
//
//   v+ = v - delta v - c_q (q + h v) + y0 sum_p w_p e_p,      q+ = q + h (v + v+)
//
// The place acts only through the product with c_q. So let that product be the second number, the bend
// z = -c_q (q + h v), which is what the partial's own spring will add to its speed. The second equation says
// that q + h v grows by 2 h v+ in the step, and therefore
//
//   v+ = (1 - delta) v + z + y0 sum_p w_p e_p,      z+ = z - 2 h c_q v+
//
// Speed and bend take turns, as in a leapfrog. It is no other step and no approximation of it.
//
// Both are counted in units of r = sqrt(y0): V = v / r, Z = z / r. The second equation stays as it is, and in
// the first a pull enters with W_p = w_p r. But a point hears the partial's speed with the same number, for
// w_p v = W_p V. One coefficient serves both ways. (V and Z are square roots of a power [sqrt(W)].)
//
// The pull. What a point hears is twice its mean speed in the small step: its speed at the start, its speed
// at the end, and twice the share w psi_pj that it takes of the row's speed v_b (w the string's own share of
// that speed, j the small step within the sample; substep.hpp, "A lever per sub-step"). Its speed at the end
// is what it would be without the pull, plus Y_p e_p. So with
//
//   S_p = sum_n W_pn V_n                                       the point's speed now
//   H_p = sum_n W_pn U_n,   U_n = (1 - delta_n) V_n + Z_n      what it will be if nothing pulls
//   Y_p = sum_n W_pn^2                                         what the point gives way to a push at once
//
// the felt's law e_p = -c (S_p + S_p+ + 2 w psi_pj v_b) / 2 gives
//
//   e_p = -g_p (S_p + H_p + 2 w psi_pj v_b),    g_p = (c / 2) / (1 + c Y_p / 2),    S_p+ = H_p + Y_p e_p
//
// That is the engine's form (cb_string.hpp), and as there the two points of a felt do not feel each other
// within a small step, because the string's prepare() turned them so. The last equation saves a sum: only H_p
// has to be summed anew. So one pass over the partials does everything: it takes the pulls into V, steps Z,
// forms the next U and adds it to H_1 and H_2, from which the next pulls follow.
//
// What the string pushes on its row. In sample m that is the growth of the momentum that the partials hold
// against the string's end, less the part of the pulls that the end carries itself:
//
//   push(m) = sum_n E_n (V_n(m+1) - V_n(m)) - sum_j sum_p (w psi_pj / K) e_p(j),      E_n = w M_n r_n / T
//
// with M_n the partial's coupling to the end (BlockSource::end) and T the sample. At one small step a sample
// both terms hold the pulls of this very sample, with the same number and opposite signs, and the engine
// leaves them out (a touch stays in its string: ADR-0016). There push(m) = sum_n E_n (U_n - V_n).
//
// Slow partials and fast ones. A slow partial changes its speed by little in a small step. The engine's bank
// forms that change first and adds it to the speed last, so the speed is rounded once, and the change's own
// rounding is too small to matter. A fast partial's change is as large as the speed, and so is its rounding.
// Hence two kinds of chunks, with the same two equations in another order. The first `slow` chunks of a
// table, up to the last one with a partial that turns by less than kSlowAngle in a small step, are careful:
//
//   kind             holds   a small step                                              operations
//   slow, if K = 1   V, Z    V+ = V + ((-delta V + Z) + sum_p W_p e_p),    Z+,   U+    9
//   slow, if K > 1   V, Z    V+ = (1 - delta) V + (Z + sum_p W_p e_p),     Z+,   U+    7
//   fast             U, Z    V+ = U + sum_p W_p e_p,                       Z+,   U+    7, or 6 if K > 1
//
// (for each partial and direction; the push takes one of them if K = 1, and one more a sample if K > 1). Only
// for K = 1 the push needs -delta V + Z by itself. Else one multiply-add takes the loss and the last sum
// together, and if it is a fused one, the speed is rounded once there too.
//
// The last small step of a block needs no U, for no pull follows it. There both kinds leave V and Z.
//
// The way in and the way out. V = v / r and Z = -(c_q / r) (q + h v) at the block's start. The way back is
// not just the inverse. The coefficients of a small step stand in the table rounded, so every partial is off
// by a hair in each of its steps, always to the same side. That adds up: over a tenth of a second to between
// 0.7 and 8 times the engine's whole rounding error, from key to key (measured). So the way out makes good
// what is missing. With A the exact map of a small step, A' the rounded one, F = K B small steps in a block
// and I the rounded way in,
//
//   out = A^F (A'^F I)^-1
//
// worked out in 32 digits when the table is made. Its three large entries are kept as sums of two doubles
// each, or their own rounding would add up in the same way, block by block; and the way out adds the second
// ones so that no rounding takes them away again. What a pull has given a partial within the block gets the
// correction of a whole block too, though it has not gone through all of it. Over a tenth of a second that
// leaves 0.03 to 0.2 of the engine's error (measured).
//
// The bridge's moves. By itself press() lets the row keep the speed that it has at the block's start. What
// the bridge does beyond that, the change d(m) of the row's speed in each sample, is known only when all
// strings of the piano have said what they push. So the moves reach the string afterwards, at its next visit:
//
//   take_answer    what the moves have left in the string if no felt lay on it
//   take_rested    what they have left in it with the felt at its resting strength on it: one table does both
//   answer_moves   that felt's pulls because of the moves, for whoever needs the pulls themselves
//   take_pulls     what given pulls have left in the string
//
// For a felt at rest press() and take_rested() are the exact string. For one that moves there is no such
// table, because it would take one for each strength. take_answer() is exact there for a move in the block's
// last sample; of the others it leaves out what the felt would have pulled against them within the block.
// Whoever needs that finds those pulls and hands them to take_pulls(), or lets the string go through the
// block once more with the moves in it.
//
// press() with moves. A bridge that is solved a block at a time (loop_contract.hpp) asks a string under such
// a felt: how would you push if I moved like this? Then press() is told the moves (Block::moves), and they
// are a part of the string's own steps. A move of the row by d comes at the end of its sample, for all
// partials alike as on a free string: as seen from the string's end, each has a place b_q d and a speed b_v d
// more (SampleStep in block_maps.hpp). In the two numbers of a small step that is
//
//   V+ = V + (b_v / r) d,      Z+ = Z - (c_q / r) (b_q + h b_v) d
//
// after the sample's push has been taken and before the next U is formed, so that H_p hears of it by itself.
// S_p and the momentum against the end each get a number of the table times d, and the points hear a row that
// is faster by d from the next sample on. It is two multiply-adds more for each partial and direction in a
// sample, whatever the felt does: no table for each strength, no second pass for the pulls.
//
// Two strings in turn. A small step needs the sums of the one before, and at the end of a pass over a short
// string the processor waits for them. press(a, b) takes the samples of two strings in turn, so that one
// fills the other's wait. That saves a tenth of the time of a short string, 3 % of a long one's (measured);
// three or four in turn gain nothing more.
//
// What it costs, on one thread of an M2 Pro. In a block of 32 samples a string of the bass takes 2.6 us for
// both directions, where block_damper.hpp under a moving pedal takes 5.4, and one of the top octaves 1.0
// instead of 3.4; the moves another 0.1 to 1 us. Making the tables takes half a millisecond for a hundred
// partials.
// They hold 192 bytes a partial, and for take_rested() another 16 for each sample of a block, 512 at B = 32.
// Times: bench/bench_blocks.cpp.
//
// Which strings. Those of BlockDampedString, whose points all keep their touches: every damper of the piano.
//
// Not here: how strong a felt is and when it moves (assemblies/dampers.hpp); the bridge; the free string's
// blocks (block_kernels.hpp) and the damped string's own partials (own_partials.hpp), in which a string goes
// on once its felt is up or at rest; hammers (block_key.hpp).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <type_traits>
#include <utility>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/resonators/block_touch.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// The tables
// ===========================================================================================================

/// The columns of a chunk of the table, kBlockLanes doubles each, in the order in which they lie: first what
/// every small step reads, so that it stays together in the nearest memory. The overview has the formulas.
enum PairColumn : int {
  kPairKeep,         ///< 1 - delta, what a small step leaves of a speed
  kPairTurn,         ///< -2 h c_q, what a speed adds to the bend
  kPairAtOne,        ///< W_1 = w_1 r, the weight at the felt's first point [sqrt(s/kg)]
  kPairAtTwo,        ///< W_2, at the second; 0 if there is none
  kPairEnd,          ///< E = w M r / T, the push on the row for a growth of V by one [N/sqrt(W)]
  kPairLoss,         ///< -delta
  kPairRowV,         ///< b_v / r, what a move of the row by one adds to V at its sample's end [sqrt(kg/s)],
  kPairRowZ,         ///< and -(c_q / r) (b_q + h b_v), what it adds to Z
  kPairIn,           ///< the way in: 1 / r, the V of a speed of one [sqrt(kg/s)]
  kPairBendQ,        ///< -c_q / r, the Z of a place of one
  kPairBendV,        ///< -h c_q / r, and of a speed of one
  kPairPlaceV,       ///< the way out: the place for a V of one
  kPairPlaceZ,       ///< and for a Z of one
  kPairSpeedV,       ///< the speed for a V of one
  kPairSpeedZ,       ///< and for a Z of one: next to nothing, for the speed is r V
  kPairRestPlaceV,   ///< what the rounding of kPairPlaceV lost; the next two likewise
  kPairRestPlaceZ,   ///< of kPairPlaceZ
  kPairRestSpeedV,   ///< of kPairSpeedV
  kPairMoveTrace,    ///< the row's moves on the free string: kTrace of a free string's table (BlockColumn),
  kPairMoveDet,      ///< its kDet,
  kPairMoveLastQ,    ///< kLastQ,
  kPairMoveLastV,    ///< kLastV,
  kPairMoveBeforeQ,  ///< kBeforeQ
  kPairMoveBeforeV,  ///< and kBeforeV
  kPairColumns       ///< how many there are
};
/// Doubles in a chunk of the table.
inline constexpr int kPairTableChunk = static_cast<int>(kPairColumns) * kBlockLanes;
/// Most points of a felt.
inline constexpr int kPairPoints = 2;

/// All numbers of a string under its felt; both directions of its motion share them. The spans are views of
/// the arena that PairDamper::init() took them from; make_pair_tables() writes everything.
template <int B>
struct PairTables {
  std::span<double> columns;  ///< the chunks, kPairTableChunk doubles each (PairColumn)
  int slow = 0;               ///< how many of them, the first, are careful in a small step
  int slow_moves = 0;         ///< and how many go by differences in a sample, for the row's moves

  std::array<double, kPairPoints> give{};  ///< Y_p, what a point gives way to a push at once [s/kg]
  /// 2 w psi_pj, what point p hears of the row's speed in small step j of a sample.
  std::array<std::array<double, kMaxTouchSteps>, kPairPoints> lever{};
  /// If K > 1: w psi_pj / K, the part of a pull that the string's end carries itself.
  std::array<std::array<double, kMaxTouchSteps>, kPairPoints> carried{};
  /// If K = 1: sum E W_p over the fast partials, what a pull adds to the momentum that they hold.
  std::array<double, kPairPoints> gives_fast{};
  /// What a move of the row by one adds at its sample's end to the speeds S_p of the points: the sum over the
  /// partials of W_p times kPairRowV.
  std::array<double, kPairPoints> row_to_points{};
  /// And to the momentum that press() carries from sample to sample: the sum of E times kPairRowV over all
  /// partials if K > 1, over the fast ones if K = 1 [kg/s].
  double row_to_held = 0.0;

  /// The resting felt's pulls r small steps after the end of the sample in which the row's speed changed by
  /// one, a row for each point [kg/s].
  TimeRows back;
  /// What a change of the row's speed by one leaves in the string at the block's end, the resting felt's
  /// answer in it: for each chunk, and in it for each sample of the change, eight places [s] and eight
  /// speeds.
  std::span<double> left;
  /// h(r), r = 1 .. B - 1, at index r: what the string under its resting felt pushes on its row r samples
  /// after the row's speed has changed by one [kg/s]. Index 0 holds 0.
  std::array<double, B> answers{};
};

/// Fills `out` for the string and the points of `source`, with a felt whose strength at rest is `resting`
/// [kg/s]: worked out in 32 digits, each number rounded once. It trusts its arguments, which
/// PairDamper::build() has checked. Plan time; allocates nothing.
template <int B>
void make_pair_tables(const TouchSource& source, double resting, PairTables<B>& out) noexcept;

// ===========================================================================================================
// The pulls of a block
// ===========================================================================================================

/// How hard a felt pulls in every small step of a block, at each point and in both directions [N]: a view of
/// size() doubles that belong to the caller.
struct PairPulls {
  double* numbers = nullptr;  ///< point after point, small step after small step, up and across in turn
  int small_steps = 0;        ///< K B, how many a block has

  /// Doubles for a block of `small_steps` small steps.
  [[nodiscard]] static constexpr int size(int small_steps) noexcept {
    return kPairPoints * kPairDirections * small_steps;
  }
  /// The pull at point p in small step i, in direction 0; the one in direction 1 follows it.
  [[nodiscard]] double* at(int p, int i) const noexcept BDSM_NONBLOCKING {
    return numbers + kPairDirections * (p * small_steps + i);
  }
};

// ===========================================================================================================
// PairDamper
// ===========================================================================================================

/// One string with a damper's felt on it, in blocks of B samples, both directions together: the overview at
/// the top of this file.
///
/// Life cycle: init from an arena; build from the string's BlockDampedString and the felt's strength at rest;
/// then any thread may run blocks. It holds coefficients only. Places, speeds, pulls and pushes are arrays of
/// the caller, so the audio path is const, and two threads may use one object for two different motions.
/// It owns no memory: its tables are views of the arena, which must outlive it. init and build at plan time.
///
/// V is the register of the two directions. The bits do not depend on it; a test asks for simd::ref.
template <int B, class V = simd::vec<double, kPairDirections>>
class PairDamper {
  static_assert(B == 16 || B == 32, "make_pair_tables() is made for these");

 public:
  /// The samples in a block.
  static constexpr int kBlock = B;

  /// An uninitialized string (partials() 0) until init.
  PairDamper() noexcept = default;
  /// Not copyable: a copy would be a second view of the same tables.
  PairDamper(const PairDamper&) = delete;
  PairDamper& operator=(const PairDamper&) = delete;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials at `steps` small steps a sample; 0
  /// for what init() refuses.
  static std::size_t required_bytes(int partials, int steps) noexcept {
    if (!sizes_ok(partials, steps)) return 0;
    const std::size_t chunks = chunks_for(partials);
    return Arena::bytes_for<double>(chunks * static_cast<std::size_t>(kPairTableChunk)) +
           Arena::bytes_for<double>(TimeRows::size(kPairPoints, steps * B)) +
           Arena::bytes_for<double>(chunks * static_cast<std::size_t>(kLeftChunk));
  }

  /// Carves the tables from the arena. invalid_argument for partials < 1 or steps outside 1 to kMaxTouchSteps
  /// (the arena untouched), out_of_memory if they do not fit; after a failure the string is uninitialized.
  /// Plan time.
  Status init(Arena& arena, int partials, int steps) noexcept {
    partials_ = chunks_ = steps_ = points_ = 0;
    built_ = false;
    tables_ = {};
    if (!sizes_ok(partials, steps)) return Status::invalid_argument;
    const std::size_t chunks = chunks_for(partials);
    tables_.columns = arena.alloc<double>(chunks * static_cast<std::size_t>(kPairTableChunk));
    tables_.back.data = arena.alloc<double>(TimeRows::size(kPairPoints, steps * B));
    tables_.back.stride = TimeRows::size(1, steps * B);
    tables_.left = arena.alloc<double>(chunks * static_cast<std::size_t>(kLeftChunk));
    if (arena.failed()) return Status::out_of_memory;
    partials_ = partials;
    chunks_ = static_cast<int>(chunks);
    steps_ = steps;
    return Status::ok;
  }

  /// Makes the tables of the string and the points of `source` (BlockDampedString::touch_source(), which only
  /// a string has whose points keep their touches), for a felt whose strength at rest is `resting` [kg/s].
  ///
  /// invalid_argument, changing nothing, unless source has partials() partials, steps() small steps and one
  /// or two points, its numbers are those of a string that can move (all finite; c_q, y0, the masses and the
  /// times positive), and resting is positive and finite. invalid_argument too if the tables made of them
  /// hold a number that is not finite (from numbers beyond any string's); then the string is not built. Again
  /// after every change of the string's coefficients. Plan time: half a millisecond for a hundred partials.
  Status build(const TouchSource& source, double resting) noexcept {
    if (partials_ == 0 || !can_take(source) || !positive(resting)) return Status::invalid_argument;
    points_ = source.places;
    small_step_s_ = 2.0 * source.partials->half;
    resting_ = resting;
    make_pair_tables<B>(source, resting, tables_);
    built_ = tables_finite();
    return built_ ? Status::ok : Status::invalid_argument;
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audio path: a block under the felt
  // ---------------------------------------------------------------------------------------------------------

  /// What press() has to know of one string's block, and where it puts what comes of it.
  struct Block {
    const PairDamper* felt = nullptr;  ///< the string and its felt, built
    double strength = 0.0;             ///< the felt's coefficient c in this block, >= 0 [kg/s]
    /// The speed of the row in each direction at the block's start [m/s].
    std::array<double, kPairDirections> speed{};
    const double* from = nullptr;  ///< the string's motion at the block's start (pair_state.hpp)
    double* to = nullptr;          ///< gets its motion at the end; may be `from`, else apart from it
    PairPulls pulls;               ///< gets the felt's pulls, small_steps() of them for each point
    /// [2 B], up and across in turn: what the string pushes on its row in each sample is added here [N].
    double* pushes = nullptr;
    /// [2 B], up and across in turn: by how much the row's speed changes in each sample [m/s], as far as that
    /// is known already. Pulls, pushes and the motion at the end are then those over a row that moves so.
    /// nullptr: the row keeps its speed.
    const double* moves = nullptr;
  };

  /// Takes one string through a block under its felt.
  BDSM_NOINLINE static void press(const Block& a) noexcept BDSM_NONBLOCKING {
    if (a.moves != nullptr)
      a.felt->steps_ == 1 ? run<true, true>(a) : run<false, true>(a);
    else
      a.felt->steps_ == 1 ? run<true, false>(a) : run<false, false>(a);
  }
  /// press(a) and press(b), and faster than one after the other: the overview's "Two strings in turn". (With
  /// moves they do go one after the other.) The two may push on one row; their motions and their pulls must
  /// lie apart.
  BDSM_NOINLINE static void press(const Block& a, const Block& b) noexcept BDSM_NONBLOCKING {
    if (a.moves != nullptr || b.moves != nullptr) {
      press(a);
      press(b);
      return;
    }
    if (a.felt->steps_ == 1)
      b.felt->steps_ == 1 ? run<true, true>(a, b) : run<true, false>(a, b);
    else
      b.felt->steps_ == 1 ? run<false, true>(a, b) : run<false, false>(a, b);
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audio path: the row's moves
  // ---------------------------------------------------------------------------------------------------------
  // moves [2 B], up and across in turn: by how much the row's speed changed in each sample of the block
  // [m/s], beyond what press() was told of it. The motion goes from `from` to `to`, which may be the same
  // array.

  /// Adds what the moves have left in the string, as though no felt had answered them.
  BDSM_NOINLINE void take_answer(const double* moves, const double* from,
                                 double* to) const noexcept BDSM_NONBLOCKING {
    const int slow = tables_.slow_moves;
    for (int c = 0; c < slow; ++c)
      answer_chunk<true>(chunk(c), moves, from + c * kPairChunk, to + c * kPairChunk);
    for (int c = slow; c < chunks_; ++c)
      answer_chunk<false>(chunk(c), moves, from + c * kPairChunk, to + c * kPairChunk);
  }

  /// Adds what the moves have left in the string with the felt on it, whose strength was resting().
  BDSM_NOINLINE void take_rested(const double* moves, const double* from,
                                 double* to) const noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < chunks_; ++c)
      rested_chunk(tables_.left.data() + c * kLeftChunk, moves, from + c * kPairChunk, to + c * kPairChunk);
  }

  /// The pulls of a felt at its resting strength because of the moves, into `to`: what it pulled beyond what
  /// press() says.
  BDSM_NOINLINE void answer_moves(const double* moves, const PairPulls& to) const noexcept BDSM_NONBLOCKING {
    for (int first = 0; first < small_steps(); first += kSumBlock) eight_pulls(first, moves, to);
  }

  /// Adds to the string's motion at the block's end what the pulls of the block have left in it.
  BDSM_NOINLINE void take_pulls(const PairPulls& pulls, double* motion) const noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < chunks_; ++c) pulled_chunk(chunk(c), pulls, motion + c * kPairChunk);
  }

  // ---------------------------------------------------------------------------------------------------------
  // Energy, and queries
  // ---------------------------------------------------------------------------------------------------------

  /// What a felt of `strength` took from the string in one direction with the pulls of a block: the sum of
  /// tau e^2 / c >= 0 over points and small steps [j], tau a small step. O(small_steps()).
  [[nodiscard]] double lost(double strength, const PairPulls& pulls,
                            int direction) const noexcept BDSM_NONBLOCKING {
    if (!(strength > 0.0)) return 0.0;  // a lifted felt pulls nothing
    double squares = 0.0;
    for (int p = 0; p < points_; ++p)
      for (int i = 0; i < small_steps(); ++i) {
        const double e = pulls.at(p, i)[direction];
        squares = bdsm::fmadd(e, e, squares);
      }
    return small_step_s_ * squares / strength;
  }
  /// h(r), r = 1 .. B - 1, at index r [kg/s]: what the string under its resting felt pushes on its row r
  /// samples after the row's speed has changed by one. Index 0 holds 0.
  [[nodiscard]] const std::array<double, B>& answers() const noexcept BDSM_NONBLOCKING {
    return tables_.answers;
  }
  /// The felt's strength at rest, for which take_rested(), answer_moves() and answers() hold [kg/s].
  [[nodiscard]] double resting() const noexcept BDSM_NONBLOCKING { return resting_; }
  /// The small steps of a block, K B.
  [[nodiscard]] int small_steps() const noexcept BDSM_NONBLOCKING { return steps_ * B; }
  /// The small steps of a sample, K.
  [[nodiscard]] int steps() const noexcept { return steps_; }
  /// The number of partials (0 until init).
  [[nodiscard]] int partials() const noexcept { return partials_; }
  /// The points of the felt; 0 until build.
  [[nodiscard]] int points() const noexcept { return points_; }
  /// The chunks of the table.
  [[nodiscard]] int chunks() const noexcept { return chunks_; }
  /// How many of them, the first, are careful in a small step.
  [[nodiscard]] int slow_chunks() const noexcept { return tables_.slow; }
  /// build() has succeeded since the last init().
  [[nodiscard]] bool built() const noexcept { return built_; }

 private:
  // ---------------------------------------------------------------------------------------------------------
  // Plan time: sizes and refusals
  // ---------------------------------------------------------------------------------------------------------

  /// Doubles in a chunk of PairTables::left: for each sample of a move eight places and eight speeds.
  static constexpr int kLeftChunk = B * 2 * kBlockLanes;

  /// What init() takes.
  static constexpr bool sizes_ok(int partials, int steps) noexcept {
    return partials >= 1 && steps >= 1 && steps <= kMaxTouchSteps;
  }
  /// The chunks that hold `partials` partials, the last one filled up with inert places.
  static constexpr std::size_t chunks_for(int partials) noexcept {
    return static_cast<std::size_t>((partials + kBlockLanes - 1) / kBlockLanes);
  }
  /// x is a number above 0.
  static bool positive(double x) noexcept { return x > 0.0 && std::isfinite(x); }

  /// Whether build() can make tables of `source`; its doc says what it asks for.
  [[nodiscard]] bool can_take(const TouchSource& source) const noexcept {
    if (source.partials == nullptr || source.places < 1 || source.places > kPairPoints) return false;
    const BlockSource& s = *source.partials;
    if (s.steps != steps_ || !positive(s.half) || !positive(s.sample) || !std::isfinite(s.weight))
      return false;
    const auto has_all = [n = static_cast<std::size_t>(partials_)](std::span<const double> column) noexcept {
      return column.size() == n;
    };
    const auto finite = [](double x) noexcept { return std::isfinite(x); };
    // The way out divides by c_q and by the root of y0; a move of the row by the mass.
    for (const std::span<const double> column : {s.c_q, s.y0, s.mass})
      if (!has_all(column) || !std::all_of(column.begin(), column.end(), positive)) return false;
    for (const std::span<const double> column : {s.delta, s.end})
      if (!has_all(column) || !std::all_of(column.begin(), column.end(), finite)) return false;
    for (std::size_t p = 0; p < static_cast<std::size_t>(source.places); ++p) {
      const std::span<const double> weight = source.weight[p];
      const auto lever = std::span(source.lever[p]).first(static_cast<std::size_t>(steps_));
      if (!has_all(weight) || !std::all_of(weight.begin(), weight.end(), finite) ||
          !std::all_of(lever.begin(), lever.end(), finite))
        return false;
    }
    return true;
  }

  /// Whether all numbers of the tables are finite: one that is not would never leave the string's motion.
  [[nodiscard]] bool tables_finite() const noexcept {
    const auto finite = [](const auto& numbers) noexcept {
      return std::all_of(numbers.begin(), numbers.end(), [](double x) noexcept { return std::isfinite(x); });
    };
    // The levers of every small step are in the resting felt's answers, `back`.
    return finite(tables_.columns) && finite(tables_.back.data) && finite(tables_.left) &&
           finite(tables_.answers) && finite(tables_.give) && finite(tables_.gives_fast) &&
           finite(tables_.row_to_points) && std::isfinite(tables_.row_to_held);
  }

  // ---------------------------------------------------------------------------------------------------------
  // What the loops work on
  // ---------------------------------------------------------------------------------------------------------

  /// f(k) for every k of a sequence, written out: for each().
  template <int... K, class F>
  BDSM_ALWAYS_INLINE static void each_of(std::integer_sequence<int, K...>, F&& f) noexcept BDSM_NONBLOCKING {
    (f(K), ...);
  }
  /// Calls f(0), f(1), ... f(N - 1), written out one after the other, so that arrays with such an index stay
  /// in registers.
  ///
  /// The pragma that other kernels have before such loops (BDSM_SIMD_UNROLL) does not do here: when clang has
  /// unrolled the last loop of a pass over a chunk, it may hand the pragma on to the loop over the chunks,
  /// and warn that this one cannot be unrolled (seen on x86-64). The scalar reference has a loop instead: its
  /// speed does not matter, and written out it would take the compiler ten times as long.
  template <int N, class F>
  BDSM_ALWAYS_INLINE static void each(F&& f) noexcept BDSM_NONBLOCKING {
    if constexpr (simd::native_type<V>)
      each_of(std::make_integer_sequence<int, N>{}, f);
    else
      for (int k = 0; k < N; ++k) f(k);
  }

  /// Coefficients of neighboring partials, one load of them.
  using Factors = simd::factors<V>;
  /// How many partials that is: 2 on NEON, else 1. The loops take as many at once, a group.
  static constexpr int kGroup = Factors::count;
  static_assert(kGroup == 1 || kGroup == 2);
  /// Groups in a chunk.
  static constexpr int kGroups = kBlockLanes / kGroup;

  /// One number of each partial of a group, in both directions: a register for each partial. (The felt's
  /// answers to the row's moves have groups of small steps in the same way.)
  struct Group {
    V of[kGroup];
  };

  /// The group whose partial k has f<k>().
  template <class F>
  BDSM_ALWAYS_INLINE static Group group(F&& f) noexcept BDSM_NONBLOCKING {
    if constexpr (kGroup == 1)
      return {{f.template operator()<0>()}};
    else
      return {{f.template operator()<0>(), f.template operator()<1>()}};
  }
  /// x for every partial.
  BDSM_ALWAYS_INLINE static Group same(V x) noexcept BDSM_NONBLOCKING {
    return group([&]<int K>() BDSM_KERNEL_LAMBDA { return x; });
  }
  /// The numbers of a group in memory, as pair_state.hpp lays a motion: both directions of its first partial
  /// at p, those of the next one after them.
  BDSM_ALWAYS_INLINE static Group load(const double* p) noexcept BDSM_NONBLOCKING {
    return group([&]<int K>() BDSM_KERNEL_LAMBDA { return V::load(p + kPairDirections * K); });
  }
  /// Writes a there.
  BDSM_ALWAYS_INLINE static void store(double* p, Group a) noexcept BDSM_NONBLOCKING {
    each<kGroup>([&](int k) BDSM_KERNEL_LAMBDA { simd::store(p + kPairDirections * k, a.of[k]); });
  }
  /// a + b.
  BDSM_ALWAYS_INLINE static Group add(Group a, Group b) noexcept BDSM_NONBLOCKING {
    return group([&]<int K>() BDSM_KERNEL_LAMBDA { return simd::add(a.of[K], b.of[K]); });
  }
  /// f a: the numbers of each partial times its own coefficient.
  BDSM_ALWAYS_INLINE static Group mul(Factors f, Group a) noexcept BDSM_NONBLOCKING {
    return group([&]<int K>() BDSM_KERNEL_LAMBDA { return f.template mul<K>(a.of[K]); });
  }
  /// f a + b.
  BDSM_ALWAYS_INLINE static Group fmadd(Factors f, Group a, Group b) noexcept BDSM_NONBLOCKING {
    return group([&]<int K>() BDSM_KERNEL_LAMBDA { return f.template fmadd<K>(a.of[K], b.of[K]); });
  }
  /// f a + b, a the same for all partials: a pull, or a move of the row.
  BDSM_ALWAYS_INLINE static Group fmadd(Factors f, V a, Group b) noexcept BDSM_NONBLOCKING {
    return fmadd(f, same(a), b);
  }

  /// Chunk c of the table.
  [[nodiscard]] const double* chunk(int c) const noexcept BDSM_NONBLOCKING {
    return tables_.columns.data() + c * kPairTableChunk;
  }
  /// The coefficients of partials n to n + kGroup - 1 in a column of a chunk.
  BDSM_ALWAYS_INLINE static Factors factors(const double* chunk, PairColumn column,
                                            int n) noexcept BDSM_NONBLOCKING {
    return Factors::load(chunk + static_cast<int>(column) * kBlockLanes + n);
  }
  /// Where a chunk of a motion has its speeds, after the places; and while a block is under way its V or U,
  /// after the Z.
  static constexpr int kSpeeds = kPairDirections * kBlockLanes;

  // ---------------------------------------------------------------------------------------------------------
  // press(): what a block hands on from small step to small step
  // ---------------------------------------------------------------------------------------------------------

  /// A sum over the partials, in both directions. Four partial sums take the partials in turn, so that no
  /// addition waits for the one before it. The order is fixed, and with it the bits: partial n goes into sum
  /// n mod 4, chunk after chunk, and at the end comes (0 + 1) + (2 + 3).
  struct Sum {
    Group part[4 / kGroup] = {};  ///< the partial sums, in groups as the partials are
    /// Those that the partials of a chunk's group j go into.
    BDSM_ALWAYS_INLINE Group& of(int j) noexcept BDSM_NONBLOCKING { return part[j % (4 / kGroup)]; }
    /// The whole sum.
    BDSM_ALWAYS_INLINE V all() const noexcept BDSM_NONBLOCKING {
      const auto sum = [&](int n) BDSM_KERNEL_LAMBDA { return part[n / kGroup].of[n % kGroup]; };
      return simd::add(simd::add(sum(0), sum(1)), simd::add(sum(2), sum(3)));
    }
  };

  /// A string's block under way: what one small step leaves for the next.
  struct Walk {
    double* state;                         ///< the caller's `to`, which holds Z and V (or U) meanwhile
    V lever[kMaxTouchSteps][kPairPoints];  ///< what the points hear of the row in small step j [m/s]
    V minus_gain[kPairPoints];             ///< -g_p, so that no pull has to be negated [kg/s]
    V give[kPairPoints];                   ///< Y_p [s/kg]
    V speed[kPairPoints];                  ///< S_p, the points' speeds now [m/s]
    V free[kPairPoints];                   ///< H_p, what they will be if nothing pulls [m/s]
    V held;       ///< sum E V at the sample's start [N]: over all partials if K > 1, the fast ones if K = 1
    V held_next;  ///< if K = 1: sum E U over the fast ones, what they will hold without this sample's pulls
    V gained;     ///< if K = 1: sum E (-delta V + Z) over the slow ones, what they gain without them
  };

  /// Where a small step stands. That decides what has to be summed in it, and what it leaves.
  enum class Place {
    within_sample,  ///< another one follows in the same sample
    ends_sample,    ///< the last of its sample: if K > 1, the push needs a sum over the speeds after it
    ends_block      ///< the last of all: no pull follows, so nothing is summed for one, and V is left, not U
  };

  /// One string's block. HostRate: it takes one small step a sample, K = 1. Moves: its row moves.
  template <bool HostRate, bool Moves>
  static void run(const Block& a) noexcept BDSM_NONBLOCKING {
    Walk w;
    a.felt->template start<HostRate>(a, w);
    for (int m = 0; m < B - 1; ++m) a.felt->template sample<HostRate, Moves, false>(m, a, w);
    a.felt->template sample<HostRate, Moves, true>(B - 1, a, w);
    a.felt->stop(w);
  }
  /// Two strings' blocks, sample by sample in turn, over rows that keep their speed.
  template <bool HostRateA, bool HostRateB>
  static void run(const Block& a, const Block& b) noexcept BDSM_NONBLOCKING {
    Walk wa, wb;
    a.felt->template start<HostRateA>(a, wa);
    b.felt->template start<HostRateB>(b, wb);
    for (int m = 0; m < B - 1; ++m) {
      a.felt->template sample<HostRateA, false, false>(m, a, wa);
      b.felt->template sample<HostRateB, false, false>(m, b, wb);
    }
    a.felt->template sample<HostRateA, false, true>(B - 1, a, wa);
    b.felt->template sample<HostRateB, false, true>(B - 1, b, wb);
    a.felt->stop(wa);
    b.felt->stop(wb);
  }

  // ---------------------------------------------------------------------------------------------------------
  // press(): the way in
  // ---------------------------------------------------------------------------------------------------------

  /// The way in for all partials, the sums that the first small step needs, and the felt's numbers.
  template <bool HostRate>
  BDSM_ALWAYS_INLINE void start(const Block& a, Walk& w) const noexcept BDSM_NONBLOCKING {
    w.state = a.to;
    Sum speed[kPairPoints], free[kPairPoints], held, held_next;
    for (int c = 0; c < tables_.slow; ++c)
      start_chunk<HostRate, true>(chunk(c), a.from + c * kPairChunk, w.state + c * kPairChunk, speed, free,
                                  held, held_next);
    for (int c = tables_.slow; c < chunks_; ++c)
      start_chunk<HostRate, false>(chunk(c), a.from + c * kPairChunk, w.state + c * kPairChunk, speed, free,
                                   held, held_next);
    w.held = held.all();
    w.held_next = held_next.all();
    const V row = V::load(a.speed.data());
    const double half = 0.5 * a.strength;
    for (std::size_t p = 0; p < kPairPoints; ++p) {
      w.speed[p] = speed[p].all();
      w.free[p] = free[p].all();
      w.give[p] = V::broadcast(tables_.give[p]);
      // A felt of one point has a second one here that hears nothing and so pulls nothing.
      w.minus_gain[p] = V::broadcast(-(half / bdsm::fmadd(half, tables_.give[p], 1.0)));
      for (std::size_t j = 0; j < static_cast<std::size_t>(steps_); ++j)
        w.lever[j][p] = simd::mul(V::broadcast(tables_.lever[p][j]), row);
    }
  }

  /// The way in for a chunk: Z and V of its partials, or Z and U, and what they add to the sums.
  template <bool HostRate, bool Slow>
  BDSM_ALWAYS_INLINE static void start_chunk(const double* c, const double* from, double* state,
                                             Sum (&speed)[kPairPoints], Sum (&free)[kPairPoints], Sum& held,
                                             Sum& held_next) noexcept BDSM_NONBLOCKING {
    each<kGroups>([&](int j) BDSM_KERNEL_LAMBDA {
      const int n = j * kGroup;
      const Factors at_one = factors(c, kPairAtOne, n);
      const Factors at_two = factors(c, kPairAtTwo, n);
      const Factors to_end = factors(c, kPairEnd, n);
      // Both are read before anything is written, for `state` may be `from`.
      const Group place = load(from + kPairDirections * n);
      const Group velocity = load(from + kSpeeds + kPairDirections * n);
      const Group v = mul(factors(c, kPairIn, n), velocity);
      const Group z = fmadd(factors(c, kPairBendQ, n), place, mul(factors(c, kPairBendV, n), velocity));
      const Group u = fmadd(factors(c, kPairKeep, n), v, z);
      store(state + kPairDirections * n, z);
      store(state + kSpeeds + kPairDirections * n, Slow ? v : u);
      speed[0].of(j) = fmadd(at_one, v, speed[0].of(j));
      speed[1].of(j) = fmadd(at_two, v, speed[1].of(j));
      free[0].of(j) = fmadd(at_one, u, free[0].of(j));
      free[1].of(j) = fmadd(at_two, u, free[1].of(j));
      if constexpr (!HostRate || !Slow) held.of(j) = fmadd(to_end, v, held.of(j));
      if constexpr (HostRate && !Slow) held_next.of(j) = fmadd(to_end, u, held_next.of(j));
    });
  }

  // ---------------------------------------------------------------------------------------------------------
  // press(): a sample
  // ---------------------------------------------------------------------------------------------------------

  /// Sample m of the block, the last one or not: its K small steps, what the string pushes on its row, and
  /// the row's move, if it moves.
  template <bool HostRate, bool Moves, bool LastSample>
  BDSM_ALWAYS_INLINE void sample(int m, const Block& a, Walk& w) const noexcept BDSM_NONBLOCKING {
    const V held = w.held;
    const V held_next = w.held_next;
    V move = V::zero();
    if constexpr (Moves) move = V::load(a.moves + kPairDirections * m);
    V share = V::zero();  // of the pulls: K = 1, what the fast partials get; K > 1, what the end carries
    const int steps = HostRate ? 1 : steps_;
    for (int j = 0; j < steps; ++j) {
      V e[kPairPoints];
      pull(j, w, e);
      each<kPairPoints>([&](int p) BDSM_KERNEL_LAMBDA {
        const auto point = static_cast<std::size_t>(p);
        const double part =
            HostRate ? tables_.gives_fast[point] : tables_.carried[point][static_cast<std::size_t>(j)];
        share = simd::fmadd(V::broadcast(part), e[p], share);
        simd::store(a.pulls.at(p, m * steps + j), e[p]);
      });
      if (j < steps - 1)
        step<HostRate, false, Place::within_sample>(e, move, w);
      else
        step<HostRate, Moves, LastSample ? Place::ends_block : Place::ends_sample>(e, move, w);
    }
    V push;
    if constexpr (HostRate) {
      // This sample's pulls are not in the push. In the next sample they belong to what the partials hold.
      push = simd::add(w.gained, simd::sub(held_next, held));
      w.held = simd::add(held_next, share);
    } else {
      push = simd::sub(simd::sub(w.held, held), share);
    }
    double* const at = a.pushes + kPairDirections * m;
    simd::store(at, simd::add(V::load(at), push));
    if constexpr (Moves && !LastSample) move_row(move, w);
  }

  /// The row has moved at the end of a sample. The partials have it already (step_chunk()); here is what they
  /// come to in the points' speeds and in the momentum against the end, and what the points hear of the row
  /// itself in the next sample.
  BDSM_ALWAYS_INLINE void move_row(V move, Walk& w) const noexcept BDSM_NONBLOCKING {
    w.held = simd::fmadd(V::broadcast(tables_.row_to_held), move, w.held);
    for (std::size_t p = 0; p < kPairPoints; ++p) {
      w.speed[p] = simd::fmadd(V::broadcast(tables_.row_to_points[p]), move, w.speed[p]);
      for (std::size_t j = 0; j < static_cast<std::size_t>(steps_); ++j)
        w.lever[j][p] = simd::fmadd(V::broadcast(tables_.lever[p][j]), move, w.lever[j][p]);
    }
  }

  /// The felt's pulls e in small step j of a sample, and the points' speeds after it.
  BDSM_ALWAYS_INLINE static void pull(int j, Walk& w, V (&e)[kPairPoints]) noexcept BDSM_NONBLOCKING {
    each<kPairPoints>([&](int p) BDSM_KERNEL_LAMBDA {
      const V heard = simd::add(simd::add(w.speed[p], w.free[p]), w.lever[j][p]);
      e[p] = simd::mul(w.minus_gain[p], heard);
      w.speed[p] = simd::fmadd(w.give[p], e[p], w.free[p]);
    });
  }

  /// One small step of all partials under the pulls e, and the sums that come of it. Moves: it ends a sample,
  /// and the row moves by `move` then.
  template <bool HostRate, bool Moves, Place Here>
  BDSM_ALWAYS_INLINE void step(const V (&e)[kPairPoints], V move, Walk& w) const noexcept BDSM_NONBLOCKING {
    Sum free[kPairPoints], held, gained;
    // For the push all partials add the same thing if K > 1; if K = 1, slow and fast ones have a sum each.
    Sum& of_slow = HostRate ? gained : held;
    for (int c = 0; c < tables_.slow; ++c)
      step_chunk<HostRate, true, Moves, Here>(chunk(c), w.state + c * kPairChunk, e, move, free, of_slow);
    for (int c = tables_.slow; c < chunks_; ++c)
      step_chunk<HostRate, false, Moves, Here>(chunk(c), w.state + c * kPairChunk, e, move, free, held);
    if constexpr (HostRate) w.gained = gained.all();
    if constexpr (HostRate && Here != Place::ends_block) w.held_next = held.all();
    if constexpr (!HostRate && Here != Place::within_sample) w.held = held.all();
    if constexpr (Here != Place::ends_block) {
      w.free[0] = free[0].all();
      w.free[1] = free[1].all();
    }
  }

  /// The small step of a chunk: the overview's two kinds.
  ///
  /// `end` gets what the push needs: if K = 1, E (-delta V + Z) of a slow partial and E U+ of a fast one; if
  /// K > 1, E V+ in a sample's last small step; the row's move comes after that. A value is stored before it
  /// is used for the last time: then that last multiply-add may take its register, and nothing has to be
  /// copied.
  template <bool HostRate, bool Slow, bool Moves, Place Here>
  BDSM_ALWAYS_INLINE static void step_chunk(const double* BDSM_RESTRICT c, double* BDSM_RESTRICT state,
                                            const V (&e)[kPairPoints], V move, Sum (&free)[kPairPoints],
                                            Sum& end) noexcept BDSM_NONBLOCKING {
    constexpr bool kKeepsSpeed = Slow || Here == Place::ends_block;  // V is left, not U
    each<kGroups>([&](int j) BDSM_KERNEL_LAMBDA {
      const int n = j * kGroup;
      const Factors keep = factors(c, kPairKeep, n);
      const Factors turn = factors(c, kPairTurn, n);
      const Factors at_one = factors(c, kPairAtOne, n);
      const Factors at_two = factors(c, kPairAtTwo, n);
      const Factors to_end = factors(c, kPairEnd, n);
      double* const bends = state + kPairDirections * n;
      double* const speeds = bends + kSpeeds;
      const Group bend = load(bends);
      const Group old = load(speeds);  // V of a slow partial, U of a fast one
      // 1. The speed after the step. A slow partial's own comes in last, on all that is small beside it.
      Group v;
      if constexpr (!Slow) {
        v = fmadd(at_two, e[1], fmadd(at_one, e[0], old));
      } else if constexpr (HostRate) {
        const Group gain = fmadd(factors(c, kPairLoss, n), old, bend);
        end.of(j) = fmadd(to_end, gain, end.of(j));
        v = add(old, fmadd(at_two, e[1], fmadd(at_one, e[0], gain)));
      } else {
        v = fmadd(keep, old, fmadd(at_two, e[1], fmadd(at_one, e[0], bend)));
      }
      if constexpr (!HostRate && Here != Place::within_sample) end.of(j) = fmadd(to_end, v, end.of(j));
      if constexpr (kKeepsSpeed && !Moves) store(speeds, v);
      // 2. The bend; and the row's move, which adds to both.
      Group z = fmadd(turn, v, bend);
      if constexpr (Moves) {
        v = fmadd(factors(c, kPairRowV, n), move, v);
        z = fmadd(factors(c, kPairRowZ, n), move, z);
        if constexpr (kKeepsSpeed) store(speeds, v);
      }
      store(bends, z);
      // 3. What the speed will be next if nothing pulls, and what the points hear of that.
      if constexpr (Here != Place::ends_block) {
        const Group u = fmadd(keep, v, z);
        if constexpr (!Slow) store(speeds, u);
        free[0].of(j) = fmadd(at_one, u, free[0].of(j));
        free[1].of(j) = fmadd(at_two, u, free[1].of(j));
        if constexpr (HostRate && !Slow) end.of(j) = fmadd(to_end, u, end.of(j));
      }
    });
  }

  // ---------------------------------------------------------------------------------------------------------
  // press(): the way out
  // ---------------------------------------------------------------------------------------------------------

  /// The way out for all partials: their places and speeds.
  BDSM_ALWAYS_INLINE void stop(const Walk& w) const noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < chunks_; ++c) stop_chunk(chunk(c), w.state + c * kPairChunk);
  }

  /// The way out for a chunk. What the rounding of its large coefficients lost is smaller than the last digit
  /// of what they give. The free string's map has the same difficulty and the remedy (block_kernels.hpp,
  /// map_row()).
  BDSM_ALWAYS_INLINE static void stop_chunk(const double* c, double* state) noexcept BDSM_NONBLOCKING {
    each<kGroups>([&](int j) BDSM_KERNEL_LAMBDA {
      const int n = j * kGroup;
      const Factors place_v = factors(c, kPairPlaceV, n);
      const Factors place_z = factors(c, kPairPlaceZ, n);
      const Factors speed_v = factors(c, kPairSpeedV, n);
      const Factors rest_place_v = factors(c, kPairRestPlaceV, n);
      const Factors rest_place_z = factors(c, kPairRestPlaceZ, n);
      const Factors rest_speed_v = factors(c, kPairRestSpeedV, n);
      const Group z = load(state + kPairDirections * n);
      const Group v = load(state + kSpeeds + kPairDirections * n);
      const Group small = mul(factors(c, kPairSpeedZ, n), z);
      store(state + kPairDirections * n, group([&]<int K>() BDSM_KERNEL_LAMBDA {
              return detail::map_row(place_z.template all<K>(), rest_place_z.template all<K>(), z.of[K],
                                     place_v.template all<K>(), rest_place_v.template all<K>(), v.of[K],
                                     V::zero());
            }));
      store(state + kSpeeds + kPairDirections * n, group([&]<int K>() BDSM_KERNEL_LAMBDA {
              return detail::map_row(speed_v.template all<K>(), rest_speed_v.template all<K>(), v.of[K],
                                     small.of[K]);
            }));
    });
  }

  // ---------------------------------------------------------------------------------------------------------
  // The row's moves and given pulls, chunk by chunk
  // ---------------------------------------------------------------------------------------------------------

  /// take_answer() for a chunk: the tail of a free string's block (block_kernels.hpp, "The tail's recursion"
  /// and "Slow partials go by differences"), here with both directions side by side. a is the running number
  /// s(m); b is s(m - 1), or for a slow partial s(m) - s(m - 1).
  template <bool Slow>
  BDSM_ALWAYS_INLINE static void answer_chunk(const double* c, const double* moves, const double* from,
                                              double* to) noexcept BDSM_NONBLOCKING {
    Factors trace[kGroups], det[kGroups];
    Group a[kGroups], b[kGroups];
    const V first = V::load(moves);
    each<kGroups>([&](int j) BDSM_KERNEL_LAMBDA {
      trace[j] = factors(c, kPairMoveTrace, j * kGroup);
      det[j] = factors(c, kPairMoveDet, j * kGroup);
      a[j] = same(first);
      b[j] = same(Slow ? first : V::zero());
    });
    for (int m = 1; m < B; ++m) {
      const Group d = same(V::load(moves + kPairDirections * m));
      each<kGroups>([&](int j) BDSM_KERNEL_LAMBDA {
        const Group next = fmadd(trace[j], a[j], fmadd(det[j], b[j], d));
        b[j] = Slow ? next : a[j];
        a[j] = Slow ? add(a[j], next) : next;
      });
    }
    each<kGroups>([&](int j) BDSM_KERNEL_LAMBDA {
      const int n = j * kGroup;
      const int places = kPairDirections * n;
      const int speeds = kSpeeds + kPairDirections * n;
      const Group q = fmadd(factors(c, kPairMoveBeforeQ, n), b[j], mul(factors(c, kPairMoveLastQ, n), a[j]));
      const Group v = fmadd(factors(c, kPairMoveBeforeV, n), b[j], mul(factors(c, kPairMoveLastV, n), a[j]));
      store(to + places, add(load(from + places), q));
      store(to + speeds, add(load(from + speeds), v));
    });
  }

  /// take_rested() for a chunk, whose part of PairTables::left begins at `left`: the moves in their order,
  /// and the motion added last.
  BDSM_ALWAYS_INLINE static void rested_chunk(const double* left, const double* moves, const double* from,
                                              double* to) noexcept BDSM_NONBLOCKING {
    constexpr int kBoth = 2 * kGroups;  // the places' groups, then the speeds', as in a motion's chunk
    Group x[kBoth];
    each<kBoth>([&](int j) BDSM_KERNEL_LAMBDA { x[j] = same(V::zero()); });
    for (int m = 0; m < B; ++m, left += kBoth * kGroup) {
      const V d = V::load(moves + kPairDirections * m);
      each<kBoth>([&](int j) BDSM_KERNEL_LAMBDA { x[j] = fmadd(Factors::load(left + j * kGroup), d, x[j]); });
    }
    each<kBoth>([&](int j) BDSM_KERNEL_LAMBDA {
      const int at = kPairDirections * j * kGroup;
      store(to + at, add(load(from + at), x[j]));
    });
  }

  /// answer_moves() for the eight small steps from `begin` on, at both points: the moves in their order. A
  /// row has eight zeros before its first number (TimeRows), so of a move that comes after some of the eight
  /// those hear nothing.
  BDSM_ALWAYS_INLINE void eight_pulls(int begin, const double* moves,
                                      const PairPulls& to) const noexcept BDSM_NONBLOCKING {
    static_assert(static_cast<int>(TimeRows::kLead) >= kSumBlock);
    constexpr int kEight = kSumBlock / kGroup;  // the groups of the eight small steps
    Group one[kEight], two[kEight];
    each<kEight>([&](int j) BDSM_KERNEL_LAMBDA { one[j] = two[j] = same(V::zero()); });
    // The felt hears a move from the sample after it on.
    const int heard = (begin + kSumBlock - 1) / steps_;
    for (int m = 0; m < heard; ++m) {
      const V d = V::load(moves + kPairDirections * m);
      const double* const of_one = tables_.back.row(0) + (begin - (m + 1) * steps_);
      const double* const of_two = tables_.back.row(1) + (begin - (m + 1) * steps_);
      each<kEight>([&](int j) BDSM_KERNEL_LAMBDA {
        one[j] = fmadd(Factors::load(of_one + j * kGroup), d, one[j]);
        two[j] = fmadd(Factors::load(of_two + j * kGroup), d, two[j]);
      });
    }
    each<kEight>([&](int j) BDSM_KERNEL_LAMBDA {
      store(to.at(0, begin + j * kGroup), one[j]);
      store(to.at(1, begin + j * kGroup), two[j]);
    });
  }

  /// take_pulls() for a chunk: its partials begin at rest and go through the block under the pulls alone;
  /// what has come together at the end is added to the motion.
  ///
  /// Each pull is weighed first, by itself. So a partial's next speed waits for an addition and a
  /// multiply-add, not for three multiply-adds, and eight partials at once keep the processor busy meanwhile.
  BDSM_ALWAYS_INLINE void pulled_chunk(const double* c, const PairPulls& pulls,
                                       double* motion) const noexcept BDSM_NONBLOCKING {
    Factors keep[kGroups], turn[kGroups];
    Group v[kGroups], z[kGroups];
    each<kGroups>([&](int j) BDSM_KERNEL_LAMBDA {
      keep[j] = factors(c, kPairKeep, j * kGroup);
      turn[j] = factors(c, kPairTurn, j * kGroup);
      v[j] = z[j] = same(V::zero());
    });
    for (int s = 0; s < small_steps(); ++s) {
      const Group one = same(V::load(pulls.at(0, s)));
      const Group two = same(V::load(pulls.at(1, s)));
      each<kGroups>([&](int j) BDSM_KERNEL_LAMBDA {
        const int n = j * kGroup;
        const Group in = fmadd(factors(c, kPairAtTwo, n), two, mul(factors(c, kPairAtOne, n), one));
        v[j] = fmadd(keep[j], v[j], add(z[j], in));
        z[j] = fmadd(turn[j], v[j], z[j]);
      });
    }
    // The way out. The rests of its coefficients would be lost in a number that is added to a larger one.
    each<kGroups>([&](int j) BDSM_KERNEL_LAMBDA {
      const int n = j * kGroup;
      double* const places = motion + kPairDirections * n;
      double* const speeds = places + kSpeeds;
      const Group q = fmadd(factors(c, kPairPlaceZ, n), z[j], mul(factors(c, kPairPlaceV, n), v[j]));
      const Group dv = fmadd(factors(c, kPairSpeedZ, n), z[j], mul(factors(c, kPairSpeedV, n), v[j]));
      store(places, add(load(places), q));
      store(speeds, add(load(speeds), dv));
    });
  }

  // ---------------------------------------------------------------------------------------------------------
  // The data
  // ---------------------------------------------------------------------------------------------------------

  PairTables<B> tables_;       ///< all coefficients
  double resting_ = 0.0;       ///< the felt's strength at rest [kg/s]
  double small_step_s_ = 0.0;  ///< tau, a small step [s]
  int partials_ = 0;           ///< how many; 0 while uninitialized
  int chunks_ = 0;             ///< of the table
  int steps_ = 0;              ///< K, the small steps in a sample
  int points_ = 0;             ///< of the felt
  bool built_ = false;         ///< build() has succeeded
};

}  // namespace bdsm
