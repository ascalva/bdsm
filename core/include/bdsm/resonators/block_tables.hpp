#pragma once
// -- Resonators / BlockString: a free string that takes B samples at a time ---------------------------------
// OBJECT:    one polarization of a string on which nothing acts but its bridge end, for blocks of B samples:
//            the table of its partials (the numbers of the map over a block and the state), its answers to
//            the bridge's moves inside a block, its energy, and an audit that takes a block sample by sample
//            beside.
// INVARIANT: the same step as the engine's own string (CBString at the host's rate, or in K small steps a
//            sample as a sub-stepped key's), exactly in exact arithmetic; every number of the table is worked
//            out with 32 digits from the bank's coefficients and rounded once; the state is physical, a
//            partial's place and speed, at a block's edges; the audio-path functions never allocate, lock or
//            call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_block_strings.cpp (against the step in 32 digits, at every sample and block's edge;
//            against CBString and against a sub-stepped key; the engine's energy; the audit's balance);
//            structural (one builder makes every table: make_block_tables); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0017 3.1, 3.2, A.1, A.3 (blocks, what they may change, the formulas, the rounding);
//            block_kernels.hpp (the passes over the table, and how a block runs); block_partials.hpp (the
//            state, its frame and its energy); junctions/block_damper.hpp (the same string under a damper);
//            cb_string.hpp (the string: fixed-end modes, the end's inertia and stiffness);
//            junctions/substep.hpp (small steps inside a sample); la/dd.hpp (32 digits).
//
// What a block needs to know of a string. The string is the engine's: partials between fixed ends, carried
// along by a bridge end that moves (cb_string.hpp). In a sample in which nothing else touches it, partial n
// is a 2 x 2 map of its place and speed, plus what the end's move does to it. This file turns the bank's
// numbers into that map and its companions; block_kernels.hpp runs them.
//
//   m_n, k_n   the partial's mass [kg] and stiffness [N/m]
//   M_n        its inertial coupling to the end (M_qb,n: the weight of the beta port) [kg];  c_n = M_n / m_n
//   w          the string's share of its row's speed: the end moves with w f, f the row's speed
//   d          the change of the row's speed in the sample [m/s]
//
// One sample. In K small steps of tau = T / K (K = 1 for a string at the host's rate) the end keeps its mean
// speed, v_b + w d / 2. Half the change of the end's speed comes before the small steps and half after them,
// and each half takes c_n w d / 2 off the partial's speed (substep.hpp, "The held flow and the node jump"):
//
//   A   = (one small step)^K                          the map of (q, v) over the sample
//   b   = -(w / 2) c_n (A_qv, 1 + A_vv)               what the end's move leaves in (q, v)
//   g   = (w M_n / T) (A_vq, A_vv - 1)                the push on the row [N] per place and speed
//
// The push is the change of the partial's part of the string's momentum, M_n v_n, over the sample, the end's
// speed standing still (hybrid_terms in cb_string.hpp: (P_free - P_now) / T). The rest of what the row feels
// belongs to the string as a whole and stays with whoever solves the bridge: the end's spring K_bb and the
// immediate answer Z d. At K = 1 the engine writes b through the bank's y0, b = -(w M_n y0 / T) (h, 1) with
// h = T / 2; it is the same number but for its last digit, and the table takes the engine's.
//
// The answers. h(r) = sum_n g A^(r-1) b is the string's push r samples after a unit move of the row: r = 1 to
// B - 1 are needed in a block. Strings on the same row share the row's moves, so their answers can be added.
//
// Why 32 digits, and rounded once. A^16 formed in double carries the rounding of four products, and it would
// be applied in every block. With tables in plain double, and no differences for slow partials, the error
// over the first millisecond was 1.8 times the engine's own; as it is here, a third of it (ADR-0017 A.3).
//
// Slow partials. Those that turn by less than kSlowAngle in a sample go by differences (block_kernels.hpp).
// At 48 kHz that is below 1.9 kHz, a quarter of the piano's partials. Whole chunks are of one kind, so every
// chunk up to the last one with a slow partial goes that way. Strings have their partials in rising order,
// which keeps that at the least; in another order nothing would be wrong, only slower.
//
// The audit. The energy is known at a block's edges only (block_partials.hpp), because inside a block the
// state is not. The audit fills that in when asked: it takes the block's samples one by one, small step by
// small step, beside the tail. Per sample it gives the energy, the loss and the force on the end, which must
// balance, H+ - H = T Rbar vbar_b - D, and it says how far its last state lies from the tail's.
//
// Cost and memory. A table takes 160 bytes a partial, and 56 more for the energy and the audit, which the
// audio path does not read otherwise. Making it takes about 0.6 us a partial.
//
// Not here: strings with a damper or a hammer on them (ADR-0017 A.2 and 3.3); the bridge, and which strings
// share a row; the choice which strings go in blocks and when; the bank's own coefficients (mode_design.hpp).

#include <array>
#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

// ===========================================================================================================
// What a table is made from
// ===========================================================================================================

/// Fills a table's coefficient columns (all but place and speed) and the answers h(1) .. h(B - 1) (answers[0]
/// is 0) from `source`, in 32 digits, each rounded once (the overview's formulas). Returns how many of the
/// chunks go by differences. Plan time; allocates nothing.
template <int B>
int make_block_tables(const BlockSource& source, std::span<double> table,
                      std::span<double, B> answers) noexcept;

// ===========================================================================================================
// BlockString
// ===========================================================================================================

/// One free string polarization in blocks of B samples: the overview at the top of this file.
///
/// Life cycle: init from an arena, build from a prepared CBString, load_state; then per block tail_head (or
/// head for the first and tail for the last); energy and store_state at a block's edge. It owns no memory:
/// its columns are views of the arena, which must outlive it. One thread at a time; build and init at plan
/// time.
template <int B>
class BlockString : public BlockPartials {
 public:
  /// The samples in a block.
  static constexpr int kBlock = B;

  /// An uninitialized string (partials() 0) until init.
  BlockString() noexcept = default;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials.
  static std::size_t required_bytes(int partials) noexcept {
    return partials < 1 ? 0 : carved_bytes(partials, kBlockChunk);
  }

  /// Carves the table and the columns behind it from the arena, for `partials` partials, all at rest and all
  /// coefficients zero. invalid_argument for partials < 1 (the arena untouched), out_of_memory if they do not
  /// fit; after a failure the string is uninitialized. Plan time.
  Status init(Arena& arena, int partials) noexcept {
    partials_ = 0;
    built_ = false;
    if (partials < 1) return Status::invalid_argument;
    if (!carve(arena, partials, kBlockChunk)) return Status::out_of_memory;
    answers_ = {};
    return Status::ok;
  }

  /// Makes the table of the free string `string`, which takes `steps` small steps in a sample of `sample_s`
  /// seconds (1 for a string at the host's rate; K for a sub-stepped key's fast string) and hangs on its row
  /// with weight `weight`. The state is left alone.
  ///
  /// invalid_argument, changing nothing, unless the string is prepared, has partials() modes and no dashpot
  /// engaged, and steps, sample_s and weight are what a step can have (1 to CBString::kMaxSteps; positive;
  /// finite). Again after every change of the string's coefficients. Plan time.
  template <class T>
  Status build(const CBString<T>& string, int steps, double sample_s, double weight,
               bool lifted = false) noexcept {
    const ModalBank<T>& bank = string.bank();
    if (partials_ == 0 || !string.prepared() || (string.dashpot_engaged() && !lifted) ||
        bank.modes() != partials_ || steps < 1 || steps > CBString<T>::kMaxSteps || !(sample_s > 0.0) ||
        !std::isfinite(sample_s) || !std::isfinite(weight))
      return Status::invalid_argument;
    take(string, steps, sample_s, weight);
    slow_ = make_block_tables<B>(source_, table_, std::span<double, B>(answers_));
    built_ = true;
    return Status::ok;
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audio path: a block
  // ---------------------------------------------------------------------------------------------------------

  /// Adds what the string will push on its row in each of the next B samples, if the row's speed stays as it
  /// is, to pushes [N] (w (P_free - P_now) / T). For a string's first block; later tail_head does it.
  void head(double* pushes) noexcept BDSM_NONBLOCKING {
    block_head<B>(table_.data(), chunks_, slow_, pushes);
  }
  /// Takes the row's B moves of the block that ends, the changes of its speed [m/s], into the state. For a
  /// string's last block.
  void tail(const double* moves) noexcept BDSM_NONBLOCKING {
    block_tail<B>(table_.data(), chunks_, slow_, moves);
  }
  /// tail(moves), then head(pushes): the string's one visit between two blocks.
  void tail_head(const double* moves, double* pushes) noexcept BDSM_NONBLOCKING {
    tail(moves);
    head(pushes);
  }
  /// The string's answers h(r), r = 1 .. B - 1 [N s/m], at index r (index 0 holds 0): what it pushes r
  /// samples after the row's speed has changed by one. block_answer sums them against a block's moves.
  [[nodiscard]] const std::array<double, B>& answers() const noexcept { return answers_; }

  // ---------------------------------------------------------------------------------------------------------
  // The audit
  // ---------------------------------------------------------------------------------------------------------

  /// tail(moves), and beside it the same block sample by sample into `audit`; u_b [m] and v_b [m/s] are the
  /// end's place and speed at the block's start. The state is the tail's, bit for bit, whether audited or
  /// not.
  ///
  /// In double and small step by small step, as the engine's string goes: some B times a tail's work. Audio
  /// thread, when asked for.
  void audited_tail(const double* moves, double u_b, double v_b,
                    BlockAudit<B>& audit) noexcept BDSM_NONBLOCKING {
    // 1. A copy of the state walks through the block.
    begin_walk();
    audit = {};
    audit.energy[0] = walk_energy(u_b, v_b);
    for (int m = 0; m < B; ++m) {
      const auto i = static_cast<std::size_t>(m);
      const BlockWalk w = walk(moves[m], u_b, v_b);
      audit.reaction[i] = w.reaction;
      audit.dissipated[i] = w.dissipated;
      audit.end_speed[i] = w.end_speed;
      audit.energy[i + 1] = walk_energy(u_b, v_b);
    }
    // 2. The tail itself, and how far apart the two states are.
    tail(moves);
    audit.apart = walk_apart();
  }

  /// The walk's next sample (BlockPartials, "The walk"): the row's speed changes by `move` [m/s]. u_b [m] and
  /// v_b [m/s], the end's place and speed, go along. O(partials times small steps).
  BlockWalk walk(double move, double& u_b, double& v_b) noexcept BDSM_NONBLOCKING {
    const double T = source_.sample;
    const double d = source_.weight * move;  // the change of the end's speed
    const double mean = fmadd(0.5, d, v_b);
    const Walked w = walk_sample(d);
    // The end's own equation (substep.hpp, "The slow equation"): its bare mass, its spring, the momentum that
    // the partials took up.
    const double reaction = schur_ * d / T + k_bb_ * fmadd(0.5 * T, mean, u_b) + w.momentum / T;
    u_b = fmadd(T, mean, u_b);
    v_b += d;
    return {w.loss, 0.0, reaction, mean};
  }

 private:
  // ---------------------------------------------------------------------------------------------------------
  // Internals
  // ---------------------------------------------------------------------------------------------------------

  /// What a sample of the audit's walk gives.
  struct Walked {
    double loss = 0.0;      ///< the partials' dissipation [J]
    double momentum = 0.0;  ///< what sum M_n v_n gained in the small steps [kg m/s]
  };
  /// Moves the walking state on by a sample in which the end's speed changes by d [m/s].
  Walked walk_sample(double d) noexcept BDSM_NONBLOCKING {
    Walked w;
    const double h = source_.half;
    for (int n = 0; n < partials_; ++n) {
      const auto i = static_cast<std::size_t>(n);
      const double kick =
          -0.5 * share(n) * d;  // half the end's change before the small steps, half after them
      const double loss = 2.0 * h * source_.delta[i] / source_.y0[i];  // tau times the damping [kg]
      double q = walk_q_[i];
      double v = walk_v_[i] + kick;
      const double before = v;
      for (int j = 0; j < source_.steps; ++j) {
        const double v1 = v - fmadd(source_.c_q[i], fmadd(h, v, q), source_.delta[i] * v);
        q = fmadd(h, v + v1, q);
        const double mean = 0.5 * (v + v1);
        w.loss = fmadd(loss * mean, mean, w.loss);
        v = v1;
      }
      w.momentum = fmadd(source_.end[i], v - before, w.momentum);
      walk_q_[i] = q;
      walk_v_[i] = v + kick;
    }
    return w;
  }

  std::array<double, B> answers_{};  ///< h(r) at r [N s/m]
};

}  // namespace bdsm
