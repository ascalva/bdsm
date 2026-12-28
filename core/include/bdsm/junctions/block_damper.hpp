#pragma once
// -- Junctions / BlockDampedString: a string with its damper on it that takes B samples at a time ----------
// OBJECT:    one polarization of a string on which a damper's felt rests, at one or two points, in blocks of
//            B samples of K small steps each: how hard the felt pulls in every small step, found from a few
//            short sums; the string's answers to the bridge with the felt on it; what the felt takes; its
//            energy, and an audit that takes a block sample by sample beside.
// INVARIANT: the same step as the engine's own string under its dashpot (cb_string.hpp at the host's rate, or
//            a sub-stepped key's fast string), exactly in exact arithmetic, for any strength c >= 0 that is
//            constant over a block; the felt only takes energy, tau c fbar^2 >= 0 in every small step at
//            each point (pulls that come from outside, settle_as(), may bring some, and the audit says so);
//            the bridge feels the damped string through its answers alone, its immediate answer stays the
//            undamped one; the same bits at every vector width; the audio-path functions never allocate,
//            lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_block_dampers.cpp (against the step in 32 digits at every sample and block's edge;
//            against the engine's own damped strings; a strength that moves; pulls from outside; the audit's
//            balance; the same bits at width 1; refusals); structural (set_strength refuses while a block is
//            open); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler
//            has it.
// SEE:       ADR-0017 3.3 and A.2 (dampers in blocks); ADR-0016 7 (why a damper's pull stays in its string);
//            pair_damper.hpp (a felt that moves, both directions of a string at once);
//            ADR-0002 Q3 (a felt at two points); block_touch.hpp (the passes over the partials, and what is
//            heard and pushed); block_partials.hpp (the state and the energy); cb_string.hpp ("The dashpot",
//            "A pair"); assemblies/dampers.hpp (how strong a damper is, and where it lies).
//
// The felt. A damper resists the string's motion under it: at each of its points p it pulls with
// e_p = -c fbar_p, fbar_p the point's mean speed over a small step. The pull itself slows the point within
// the step, by Y_pp e_p / 2, with Y_pp what the point gives way to a push at once. Solved for the pull, with
// s_p twice the mean speed that the point would have without it (block_touch.hpp, "What acts, and what is
// heard"):
//
//   e_p(i) = -g_p s_p(i),     g_p = (c / 2) / (1 + c Y_pp / 2)
//
// the engine's own form (cb_string.hpp). The two points of a felt do not feel each other within a small step,
// because the string's prepare() turned them so; from one small step to the next they do.
//
// A block. What the points hear is known but for the pulls of the block itself and for the bridge's moves.
// Let L stand for what the points hear of the pulls, one small step after the other (`heard`), and U for what
// they hear of the row's moves (`moved`). Then for all small steps of the block together
//
//   s = s0 + L e + U d,   e = -g s    so    e = G (s0 + U d),    G = -(1/g + L)^-1
//
// L reaches forward in time only, and so does G; both depend on the distance in time alone. So G is a row of
// numbers for each pair of points as well: the pulls r small steps after the points have heard a unit, the
// damper's answer. It is found once for every strength of the felt, one small step after the other:
//
//   G(0) = -g,    G(r) = -g sum_{k < r} L(r - 1 - k) G(k)
//
// and then a block needs sums of products only, in no particular order of time, which a processor does many
// of at once. (Solved anew in each block, small step by small step, the pulls took two to four times as long:
// every one waits for the one before.) They come in two parts,
//
//   e0 = G s0    the steady pulls, if the row goes on at its present speed;    E = G U    the pulls r small
//   e  = e0 + E d                                       steps after the sample of a unit move of the row
//
// The steady pulls are known when the head is, and what they push on the row joins the partials' own pushes.
// That is all the bridge needs, together with what the damped string answers to a unit move of the row:
//
//   h(r) = h_free(r) + what the pulls E push r samples after the move                         damped answers
//
// So a block goes like this:
//
//   head(speed, pushes)    how the points move and what the partials push; the steady pulls and their pushes
//   ... the bridge, sample by sample, with answers() ...
//   settle(moves)          the pulls
//   set_strength(c)        only here, at a control tick: G, E and h for the blocks to come
//   tail(moves)            the state
//
// tail settles by itself when settle was not called. set_strength between a block's settle and its tail
// leaves that block's pulls as they are: it is finished with the strength it began with.
//
// G, E and h depend on the string's numbers and on c, not on its motion. A piano's string has the same
// numbers in both directions of its motion, and one damper for the two. So one direction can work them out
// and the other one take them over (set_strength_as), as the strings on a live board do while a damper moves
// (cluster_blocks.hpp, "Twins").
//
// Pulls from outside. A felt that moves is found faster with all partials in step, for both directions of
// a string at once (pair_damper.hpp); and where the bridge is solved for a whole block at a time, as the
// full soundboard's will be, a felt may have to pull a little more than its law says, so that the string
// has pushed what the bridge was told. Such pulls come by settle_as() in place of settle(). The tail takes
// them as they are, and so does the audit: it gets what the felt took in a small step from each pull and
// the speed of its point, -tau e fbar. That is tau c fbar^2 for a felt's own pull and can be less than 0
// for any other.
//
// What it costs. Per partial and sample some 12 operations at one small step a sample and 20 at two, for a
// felt of two points, against 5 for a free string (block_touch.hpp); and per string and block of 16 samples
// 1,500 and 4,000 multiply-adds for the short sums. The tables take 192 bytes a partial, 72 more for the
// energy and the audit, which the audio path does not read otherwise, and 3 and 5 kB for the short sums.
// Times: bench/bench_blocks.cpp.
//
// Which strings. Every point must keep its touches (CBString::keeps): then no pull reaches the bridge, and no
// move of the bridge the felt, in the sample in which it happens. All 69 dampers of the piano do, at 44.1 kHz
// and above. build() refuses any other string; it goes sample by sample.
//
// Not here: hammers (block_key.hpp); which strings share a row, and the bridge; when a string goes in
// blocks, and when it changes to a free string's table (copy_state: a lifted damper costs nothing there);
// damped strings by partials of their own (ADR-0017 3.4).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/resonators/block_touch.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// BlockDampedString
// ===========================================================================================================

/// One string polarization with a damper's felt on it, in blocks of B samples: the overview at the top of
/// this file.
///
/// Life cycle: init from an arena, build from a prepared CBString with its dashpot's port, set_strength,
/// load_state; then per block head, (the bridge), tail; at a control tick settle, set_strength, tail; energy
/// and store_state at a block's edge. It owns no memory: its rows are views of the arena, which must outlive
/// it. One thread at a time; init and build at plan time.
///
/// Lanes: the most lanes that its loops take at once. The bits do not depend on it; a test asks for 1.
template <int B, int Lanes = kBlockLanes>
class BlockDampedString : public BlockPartials {
 public:
  /// The samples in a block.
  static constexpr int kBlock = B;
  /// Most points of a felt.
  static constexpr int kMaxPoints = 2;

  /// An uninitialized string (partials() 0) until init.
  BlockDampedString() noexcept = default;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials at `steps` small steps a sample,
  /// with a felt of `points` points; 0 for what init() refuses.
  static std::size_t required_bytes(int partials, int steps, int points) noexcept {
    if (!sizes_ok(partials, steps, points)) return 0;
    std::size_t bytes =
        carved_bytes(partials, touch_chunk(points)) +
        static_cast<std::size_t>(points) * Arena::bytes_for<double>(static_cast<std::size_t>(partials));
    for (const Rows& r : rows_for(steps, points))
      bytes += Arena::bytes_for<double>(TimeRows::size(r.rows, r.length));
    return bytes;
  }

  /// Carves the string's rows from the arena, all at rest and every coefficient zero. invalid_argument for
  /// partials < 1, steps outside 1 to kMaxTouchSteps or points outside 1 to kMaxPoints (the arena
  /// untouched), out_of_memory if they do not fit; after a failure the string is uninitialized. Plan time.
  Status init(Arena& arena, int partials, int steps, int points) noexcept {
    partials_ = 0;
    built_ = false;
    if (!sizes_ok(partials, steps, points)) return Status::invalid_argument;
    if (!carve(arena, partials, touch_chunk(points))) return Status::out_of_memory;
    partials_ = 0;  // until everything else fits as well
    for (std::size_t p = 0; p < static_cast<std::size_t>(points); ++p)
      at_[p] = arena.alloc<double>(static_cast<std::size_t>(partials));
    TimeRows* const mine[] = {&sums_.heard, &sums_.moved, &sums_.pushed, &gives_, &back_, &steady_, &pulls_};
    const auto sizes = rows_for(steps, points);
    for (std::size_t i = 0; i < sizes.size(); ++i) {
      mine[i]->data = arena.alloc<double>(TimeRows::size(sizes[i].rows, sizes[i].length));
      mine[i]->stride = TimeRows::size(1, sizes[i].length);
    }
    if (arena.failed()) return Status::out_of_memory;
    partials_ = partials;
    steps_ = steps;
    points_ = points;
    free_ = {}, answers_ = {}, gain_ = {}, give_ = {}, lever_ = {}, settled_gain_ = {};
    strength_ = settled_strength_ = 0.0;
    phase_ = Phase::closed;
    return Status::ok;
  }

  /// Makes the tables of `string`, which takes the steps of init() in a sample of `sample_s` seconds and
  /// hangs on its row with weight `weight`, for the felt at its dashpot's port or ports. The state is left
  /// alone; the felt is lifted (strength 0) and no block is open.
  ///
  /// invalid_argument, changing nothing, unless the string is prepared, has partials() modes, a dashpot with
  /// the points of init() that all keep their touches, and sample_s and weight are what a step can have
  /// (positive; finite). Again after every change of the string's coefficients. Plan time.
  template <class T>
  Status build(const CBString<T>& string, double sample_s, double weight) noexcept {
    if (partials_ == 0 || !string.prepared() || string.bank().modes() != partials_ ||
        string.dashpot_points() != points_ || !(sample_s > 0.0) || !std::isfinite(sample_s) ||
        !std::isfinite(weight))
      return Status::invalid_argument;
    const int port = string.dashpot_port();
    for (int p = 0; p < points_; ++p)
      if (!string.keeps(port + p)) return Status::invalid_argument;
    take(string, steps_, sample_s, weight);
    for (int p = 0; p < points_; ++p) {
      const auto i = static_cast<std::size_t>(p);
      for (int n = 0; n < partials_; ++n)
        at_[i][static_cast<std::size_t>(n)] = string.bank().weight(port + p, n);
      string.levers(port + p, steps_, lever_[i].data());
      give_[i] = string.bank().Y0(port + p, port + p);
    }
    sums_.free = free_;
    slow_ = make_touch_tables<B>(touch_source(), table_, sums_);
    built_ = true;
    phase_ = Phase::closed;
    (void)set_strength(0.0);
    return Status::ok;
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audio path: the damper's strength, at a block's edge
  // ---------------------------------------------------------------------------------------------------------

  /// The felt's coefficient c [kg/s] from the next head() on; 0 while it is lifted. Makes the damper's answer
  /// G anew, and with it E and the damped answers: O((K B)^2), some three times the short sums of a block.
  ///
  /// invalid_argument for a c that is negative or not finite, not_ready while a block is open that has not
  /// been settled (or before build()); then nothing changes. Audio thread, at a control tick.
  Status set_strength(double c) noexcept BDSM_NONBLOCKING {
    if (!(c >= 0.0) || !std::isfinite(c)) return Status::invalid_argument;
    if (!built_ || phase_ == Phase::open) return Status::not_ready;
    strength_ = c;
    const double hc = 0.5 * c;
    for (std::size_t p = 0; p < kMaxPoints; ++p) gain_[p] = hc / fmadd(hc, give_[p], 1.0);
    if (points_ == 2)
      close<2>();
    else
      close<1>();
    return Status::ok;
  }
  /// set_strength(like.strength()) for a string that is the same as `like` to the last bit: the same
  /// touch_source(), the same weight on its row. That is the caller's to know. It takes over what `like` has
  /// worked out, so the bits are those of set_strength(), for a small part of its price: a copy.
  ///
  /// invalid_argument, changing nothing, for a `like` that is not built or has other sizes; not_ready as
  /// set_strength() says it. `like` may have a block open. Audio thread, at a control tick.
  Status set_strength_as(const BlockDampedString& like) noexcept BDSM_NONBLOCKING {
    if (!like.built_ || like.partials_ != partials_ || like.steps_ != steps_ || like.points_ != points_)
      return Status::invalid_argument;
    if (!built_ || phase_ == Phase::open) return Status::not_ready;
    strength_ = like.strength_;
    gain_ = like.gain_;
    std::copy_n(like.gives_.data.data(), gives_.data.size(), gives_.data.data());
    std::copy_n(like.back_.data.data(), back_.data.size(), back_.data.data());
    answers_ = like.answers_;
    return Status::ok;
  }
  /// The felt's coefficient c [kg/s], as set.
  [[nodiscard]] double strength() const noexcept BDSM_NONBLOCKING { return strength_; }

  // ---------------------------------------------------------------------------------------------------------
  // The audio path: a block
  // ---------------------------------------------------------------------------------------------------------

  /// Opens a block: adds what the string will push on its row in each of the next B samples to pushes [N], if
  /// the row keeps the speed `speed` [m/s] that it has now. The felt's pulls are in it.
  void head(double speed, double* pushes) noexcept BDSM_NONBLOCKING {
    if (points_ == 2)
      open<2>(speed, pushes);
    else
      open<1>(speed, pushes);
    phase_ = Phase::open;
  }
  /// The pulls of the open block, now that the row's B moves, the changes of its speed [m/s], are known.
  /// Needed before set_strength(); otherwise tail() does it.
  void settle(const double* moves) noexcept BDSM_NONBLOCKING {
    if (points_ == 2)
      add_moves<2>(moves);
    else
      add_moves<1>(moves);
    settled_strength_ = strength_;
    settled_gain_ = gain_;
    phase_ = Phase::settled;
  }
  /// In place of settle(): the open block's pulls as somebody else has found them. e[p apart + i every]
  /// is the one at point p in small step i < steps() B [N]. The tail and the audit take them as they are;
  /// what they took from the string is in the audit alone, and lost() is 0.
  void settle_as(const double* e, std::size_t apart, std::size_t every = 1) noexcept BDSM_NONBLOCKING {
    for (std::size_t p = 0; p < static_cast<std::size_t>(points_); ++p) {
      double* const pull = pulls_.row(static_cast<int>(p));
      for (std::size_t i = 0; i < static_cast<std::size_t>(steps_ * B); ++i)
        pull[i] = e[p * apart + i * every];
    }
    settled_strength_ = 0.0;
    settled_gain_ = {};
    phase_ = Phase::given;
  }
  /// Closes the block that head() opened: its pulls and the row's B moves taken into the state.
  void tail(const double* moves) noexcept BDSM_NONBLOCKING {
    if (phase_ == Phase::open) settle(moves);
    if (points_ == 2)
      touch_tail<B, 2, kWide<kBlockLanes>>(table_.data(), chunks_, slow_, steps_, moves, pulls_.row(0),
                                           pulls_.stride);
    else
      touch_tail<B, 1, kWide<kBlockLanes>>(table_.data(), chunks_, slow_, steps_, moves, pulls_.row(0),
                                           pulls_.stride);
    phase_ = Phase::closed;
  }
  /// tail(moves), then head(speed, pushes): the string's one visit between two blocks. speed is the row's
  /// after the moves.
  void tail_head(const double* moves, double speed, double* pushes) noexcept BDSM_NONBLOCKING {
    tail(moves);
    head(speed, pushes);
  }

  /// Forgets an open block: the state is still the one that it began with. For a string that leaves its block
  /// (a hammer strikes it) and goes on sample by sample.
  void abandon() noexcept BDSM_NONBLOCKING { phase_ = Phase::closed; }

  /// The damped string's answers h(r), r = 1 .. B - 1 [N s/m], at index r (index 0 holds 0): what it pushes r
  /// samples after the row's speed has changed by one. They change with set_strength().
  [[nodiscard]] const std::array<double, B>& answers() const noexcept BDSM_NONBLOCKING { return answers_; }

  /// The felt's pull at point p in small step i of the last settled block, i < steps B [N].
  [[nodiscard]] double pull(int p, int i) const noexcept BDSM_NONBLOCKING { return pulls_.row(p)[i]; }
  /// What the felt took from the string in the last settled block, sum tau e^2 / c >= 0 [J]; 0 if its
  /// pulls came by settle_as(). O(K B).
  [[nodiscard]] double lost() const noexcept BDSM_NONBLOCKING {
    if (!(settled_strength_ > 0.0)) return 0.0;
    double squares = 0.0;
    for (int p = 0; p < points_; ++p)
      for (int i = 0; i < steps_ * B; ++i) squares = fmadd(pull(p, i), pull(p, i), squares);
    return 2.0 * source_.half * squares / settled_strength_;
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audit
  // ---------------------------------------------------------------------------------------------------------

  /// tail(moves), and beside it the same block sample by sample into `audit`; u_b [m] and v_b [m/s] are the
  /// end's place and speed at the block's start. The state is the tail's, bit for bit, whether audited or
  /// not.
  ///
  /// In double and small step by small step, as the engine's string goes, and without the short sums: it
  /// finds the pulls from the partials, unless they came by settle_as(). Some 2 B times a tail's work.
  /// Audio thread, when asked for.
  void audited_tail(const double* moves, double u_b, double v_b,
                    BlockAudit<B>& audit) noexcept BDSM_NONBLOCKING {
    if (phase_ == Phase::open) settle(moves);
    // 1. A copy of the state walks through the block.
    begin_walk();
    audit = {};
    audit.energy[0] = walk_energy(u_b, v_b);
    for (int m = 0; m < B; ++m) {
      const auto i = static_cast<std::size_t>(m);
      const BlockWalk w = walk(moves[m], u_b, v_b);
      audit.reaction[i] = w.reaction;
      audit.dissipated[i] = w.dissipated;
      audit.felt[i] = w.felt;
      audit.end_speed[i] = w.end_speed;
      audit.energy[i + 1] = walk_energy(u_b, v_b);
    }
    // 2. The tail itself, and how far apart the two states are.
    tail(moves);
    audit.apart = walk_apart();
  }

  /// The walk's next sample (BlockPartials, "The walk"): the row's speed changes by `move` [m/s]. u_b [m] and
  /// v_b [m/s], the end's place and speed, go along. The felt presses as it does in the block under way, or
  /// pulls what settle_as() was told. O(partials times small steps).
  BlockWalk walk(double move, double& u_b, double& v_b) noexcept BDSM_NONBLOCKING {
    const double T = source_.sample;
    const double d = source_.weight * move;  // the change of the end's speed
    const double mean = fmadd(0.5, d, v_b);
    // After settle() the felt may have been given another strength already, for the next block.
    const bool settled = phase_ == Phase::settled;
    const int first = phase_ == Phase::given ? steps_ * walked_ : -1;
    const Walked w =
        walk_sample(d, mean, settled ? settled_gain_ : gain_, settled ? settled_strength_ : strength_, first);
    ++walked_;
    // The end's own equation (substep.hpp, "The slow equation"): its bare mass, its spring, the momentum that
    // the partials took up, less the share of the pulls that the end carries.
    const double reaction = schur_ * d / T + k_bb_ * fmadd(0.5 * T, mean, u_b) + w.momentum / T - w.carried;
    u_b = fmadd(T, mean, u_b);
    v_b += d;
    return {w.loss, w.felt, reaction, mean};
  }

  // ---------------------------------------------------------------------------------------------------------
  // Queries
  // ---------------------------------------------------------------------------------------------------------

  /// The small steps in a sample.
  [[nodiscard]] int steps() const noexcept { return steps_; }
  /// The points of the felt; 0 until init.
  [[nodiscard]] int points() const noexcept { return points_; }
  /// The short sums, and their distances, for a test.
  [[nodiscard]] const TouchSums& sums() const noexcept { return sums_; }
  /// String and felt as the last build() took them, for whoever makes other tables of them
  /// (own_partials.hpp). Views of this object's own numbers.
  [[nodiscard]] TouchSource touch_source() const noexcept {
    TouchSource source;
    source.partials = &source_;
    source.places = points_;
    for (std::size_t p = 0; p < static_cast<std::size_t>(points_); ++p)
      source.weight[p] = at_[p], source.lever[p] = lever_[p];
    return source;
  }

 private:
  // ---------------------------------------------------------------------------------------------------------
  // Sizes
  // ---------------------------------------------------------------------------------------------------------

  /// The vector width of a loop whose natural chunk is L lanes.
  template <int L>
  static constexpr int kWide =
      simd::chunk_width<double, L>() < Lanes ? simd::chunk_width<double, L>() : Lanes;

  /// How many rows of how many numbers.
  struct Rows {
    int rows, length;
  };
  /// The rows of a string: heard, moved, pushed (TouchSums), G, E, e0 and e.
  static constexpr std::array<Rows, 7> rows_for(int steps, int points) noexcept {
    const int pairs = points * (points + 1) / 2, F = steps * B;
    return {
        {{pairs, F}, {points, F}, {points * steps, B}, {pairs, F}, {points, F}, {points, F}, {points, F}}};
  }
  /// Most small steps in a block, for the arrays on the stack.
  static constexpr int kMostSteps = B * kMaxTouchSteps;

  /// What init() takes.
  static constexpr bool sizes_ok(int partials, int steps, int points) noexcept {
    return partials >= 1 && steps >= 1 && steps <= kMaxTouchSteps && points >= 1 && points <= kMaxPoints;
  }

  // ---------------------------------------------------------------------------------------------------------
  // The felt's short sums
  // ---------------------------------------------------------------------------------------------------------

  /// The short sums' vector width.
  static constexpr int kSumWide = kWide<kSumBlock>;

  /// set_strength: the damper's answer G, the pulls E after a unit move of the row, the damped answers.
  template <int P>
  void close() noexcept BDSM_NONBLOCKING {
    constexpr int kN = kSumBlock;
    const int F = steps_ * B;
    // 1. The first eight numbers of G, one small step after the other: row p P + q holds how point p pulls
    //    after point q has heard a unit. They are also what the damper answers within any eight small steps
    //    that follow each other.
    alignas(kCacheLine) double first[TimeRows::size(P * P, kN)] = {};
    const TimeRows near{first, TimeRows::size(1, kN)};
    for (int r = 0; r < kN; ++r)
      for (int p = 0; p < P; ++p)
        for (int q = 0; q < P; ++q) {
          double heard[P] = {};  // of the pulls at each point, so that a processor need not wait
          for (int k = 0; k < r; ++k)
            for (int o = 0; o < P; ++o)
              heard[o] = fmadd(sums_.heard.row(RowByPair::of(p, o))[r - 1 - k],
                               near.row(RowBySquare<P>::of(o, q))[k], heard[o]);
          double all = r == 0 && p == q ? 1.0 : 0.0;
          for (int o = 0; o < P; ++o) all += heard[o];
          near.row(RowBySquare<P>::of(p, q))[r] = -(gain_[static_cast<std::size_t>(p)] * all);
        }
    // 2. The others eight at a time, column by column (q): what the points hear of all pulls before the
    //    eight, and the pulls that answer it. G is the same both ways, so of the second column only the
    //    second point is new; the first one is carried along for the sums.
    for (int q = 0; q < P; ++q) {
      alignas(kCacheLine) double g[P * kMostSteps];
      alignas(kCacheLine) double hears[P * kMostSteps];
      for (int p = 0; p < P; ++p) std::copy_n(near.row(RowBySquare<P>::of(p, q)), kN, g + p * kMostSteps);
      for (int from = kN; from < F; from += kN) {
        short_sums<P, P, RowByPair, kSumWide>(sums_.heard, 1, 1, g, kMostSteps, 1, from, hears, kMostSteps,
                                              from, from + kN);
        short_sums<P, P, RowBySquare<P>, kSumWide>(near, 0, 1, hears + from, kMostSteps, 1, kN, g + from,
                                                   kMostSteps, 0, kN);
      }
      for (int p = q; p < P; ++p) std::copy_n(g + p * kMostSteps, F, gives_.row(RowByPair::of(p, q)));
    }
    // 3. E = G U.
    short_sums<P, P, RowByPair, kSumWide>(gives_, 0, 1, sums_.moved.row(0), sums_.moved.stride, 1, F,
                                          back_.row(0), back_.stride, 0, F);
    // 4. What the row hears of it. E begins in the sample after the move, so its push in sample r - 1 is the
    //    answer at r.
    double push[B];
    pushes_of<P>(back_, push);
    for (std::size_t r = 1; r < static_cast<std::size_t>(B); ++r) answers_[r] = free_[r] + push[r - 1];
  }

  /// head: the partials' part, the steady pulls, and what these push.
  template <int P>
  void open(double speed, double* pushes) noexcept BDSM_NONBLOCKING {
    // 1. The points' speeds at the small steps' edges, the string's end standing still.
    constexpr std::size_t kStride = kMostSteps + kSumBlock;
    alignas(kCacheLine) double flows[P * kStride];
    touch_head<B, P, kWide<kSumLanes>>(table_.data(), chunks_, slow_, steps_, flows, kStride, pushes);
    // 2. What they hear: the speeds at both edges of a small step, and twice their share of the end's speed.
    const double twice = 2.0 * source_.weight * speed;
    alignas(kCacheLine) double hears[P * kStride];
    for (std::size_t p = 0; p < static_cast<std::size_t>(P); ++p) {
      const double* f = flows + p * kStride;
      double* s = hears + p * kStride;
      for (int m = 0; m < B; ++m)
        for (std::size_t j = 0; j < static_cast<std::size_t>(steps_); ++j, ++f, ++s)
          *s = fmadd(lever_[p][j], twice, f[0] + f[1]);
    }
    // 3. The felt.
    const int F = steps_ * B;
    short_sums<P, P, RowByPair, kSumWide>(gives_, 0, 1, hears, kStride, 1, F, steady_.row(0), steady_.stride,
                                          0, F);
    double push[B];
    pushes_of<P>(steady_, push);
    for (int m = 0; m < B; ++m) pushes[m] += push[m];
  }
  /// What the pulls push on the row, sample by sample, into push [B]: the small steps of a sample one after
  /// the other.
  template <int P>
  void pushes_of(const TimeRows& pulls, double* push) const noexcept BDSM_NONBLOCKING {
    std::fill_n(push, B, 0.0);
    for (int j = 0; j < steps_; ++j) {
      // Rows j and K + j of `pushed`: small step j of each point.
      const TimeRows mine{sums_.pushed.data.subspan(static_cast<std::size_t>(j) * sums_.pushed.stride),
                          sums_.pushed.stride * static_cast<std::size_t>(steps_)};
      double part[B];
      short_sums<1, P, RowBySource, kSumWide>(mine, 0, 1, pulls.row(0) + j, pulls.stride, steps_, B, part, B,
                                              0, B);
      for (int m = 0; m < B; ++m) push[m] += part[m];
    }
  }
  /// settle: e = e0 + E d.
  template <int P>
  void add_moves(const double* moves) noexcept BDSM_NONBLOCKING {
    const int F = steps_ * B;
    short_sums<P, 1, RowByPlace, kSumWide>(back_, steps_, steps_, moves, 0, 1, B, pulls_.row(0),
                                           pulls_.stride, 0, F);
    for (int p = 0; p < P; ++p) {
      const double* const steady = steady_.row(p);
      double* const e = pulls_.row(p);
      for (int i = 0; i < F; ++i) e[i] += steady[i];
    }
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audit's walk
  // ---------------------------------------------------------------------------------------------------------

  /// What a sample of the audit's walk gives.
  struct Walked {
    double loss = 0.0;      ///< the partials' dissipation [J]
    double felt = 0.0;      ///< the felt's [J]
    double momentum = 0.0;  ///< what sum M_n v_n gained in the small steps [kg m/s]
    double carried = 0.0;   ///< the mean share of the pulls that the end carries [N]
  };
  /// Moves the walking state on by a sample in which the end's speed changes by d [m/s] and is `mean` in the
  /// mean, under a felt of `strength` whose points have the gains `gain` (g_p); or, if `first` is not
  /// negative, under the pulls that settle_as() was told, from the block's small step `first` on.
  Walked walk_sample(double d, double mean, const std::array<double, kMaxPoints>& gain, double strength,
                     int first) noexcept BDSM_NONBLOCKING {
    Walked w;
    const double h = source_.half;
    const auto each = [this](auto&& f) noexcept BDSM_NONBLOCKING {
      for (std::size_t i = 0; i < static_cast<std::size_t>(partials_); ++i) f(i);
    };
    double before = 0.0, after = 0.0;
    // Half the end's change before the small steps, half after them.
    each([&](std::size_t i) noexcept BDSM_NONBLOCKING {
      walk_v_[i] = fmadd(-0.5 * share(static_cast<int>(i)), d, walk_v_[i]);
      before = fmadd(source_.end[i], walk_v_[i], before);
    });
    for (int j = 0; j < steps_; ++j) {
      // 1. What the points hear, and the pulls.
      std::array<double, kMaxPoints> pull{};
      for (int p = 0; p < points_; ++p) {
        const auto k = static_cast<std::size_t>(p);
        const double lever = lever_[k][static_cast<std::size_t>(j)];
        double s = 2.0 * lever * mean;
        each([&](std::size_t i) noexcept BDSM_NONBLOCKING {
          s = fmadd(at_[k][i], walk_v_[i] + free_speed(i), s);
        });
        pull[k] = first < 0 ? -(gain[k] * s) : pulls_.row(p)[first + j];
        w.carried += lever * pull[k] / steps_;
        // s is twice the point's mean speed without the pull, which adds Y_pp e to it.
        if (first >= 0)
          w.felt -= h * pull[k] * fmadd(give_[k], pull[k], s);
        else if (strength > 0.0)
          w.felt += 2.0 * h * pull[k] * pull[k] / strength;
      }
      // 2. The partials with them.
      each([&](std::size_t i) noexcept BDSM_NONBLOCKING {
        double push = 0.0;
        for (std::size_t k = 0; k < static_cast<std::size_t>(points_); ++k)
          push = fmadd(at_[k][i], pull[k], push);
        const double v = walk_v_[i];
        const double v1 = fmadd(source_.y0[i], push, free_speed(i));
        const double speed = 0.5 * (v + v1);
        w.loss += 2.0 * h * source_.delta[i] / source_.y0[i] * speed * speed;
        walk_q_[i] = fmadd(h, v + v1, walk_q_[i]);
        walk_v_[i] = v1;
      });
    }
    each([&](std::size_t i) noexcept BDSM_NONBLOCKING {
      after = fmadd(source_.end[i], walk_v_[i], after);
      walk_v_[i] = fmadd(-0.5 * share(static_cast<int>(i)), d, walk_v_[i]);
    });
    w.momentum = after - before;
    return w;
  }
  /// The speed of walking partial i after a small step in which nothing acts on it.
  [[nodiscard]] double free_speed(std::size_t i) const noexcept BDSM_NONBLOCKING {
    const double v = walk_v_[i];
    return v - fmadd(source_.c_q[i], fmadd(source_.half, v, walk_q_[i]), source_.delta[i] * v);
  }

  /// Where a block stands: none begun, head() done, its pulls found here, its pulls told by settle_as().
  enum class Phase : unsigned char { closed, open, settled, given };

  std::array<std::span<double>, kMaxPoints> at_;  ///< per point: its weight for each partial
  TouchSums sums_;                                ///< what is heard and pushed; they do not change
  TimeRows gives_;   ///< G: the pulls after a point has heard a unit [kg/s], a row for each pair of points
  TimeRows back_;    ///< E: the pulls after a unit move of the row [kg/s], a row for each point
  TimeRows steady_;  ///< e0: the pulls if the row keeps its speed [N], a row for each point
  TimeRows pulls_;   ///< e: those of the last settled block [N]
  std::array<double, B> free_{};                                        ///< h_free(r) [N s/m]
  std::array<double, B> answers_{};                                     ///< h(r) [N s/m]
  std::array<std::array<double, kMaxTouchSteps>, kMaxPoints> lever_{};  ///< psi_pj
  std::array<double, kMaxPoints> give_{};                               ///< Y_pp [s/kg]
  std::array<double, kMaxPoints> gain_{};                               ///< g_p [kg/s]
  std::array<double, kMaxPoints> settled_gain_{};  ///< and those of the last settled block
  double strength_ = 0.0;                          ///< c [kg/s]
  double settled_strength_ = 0.0;                  ///< and that of the last settled block
  int steps_ = 0;                                  ///< K
  int points_ = 0;                                 ///< of the felt
  Phase phase_ = Phase::closed;                    ///< of the block
};

}  // namespace bdsm
