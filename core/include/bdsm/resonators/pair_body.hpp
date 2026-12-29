#pragma once
// -- Resonators / PairBody: a string's numbers, its energy and its books, for both of its directions --------
// OBJECT:    what a string is, whoever takes it through its blocks: its partials, its end on the bridge and
//            the points where its damper's felt lies, read from the two prepared strings that stand for its
//            directions in the piano and kept once; its energy in a given state; and the walk, which takes a
//            copy of a state through a block small step by small step and keeps the books of every sample.
// INVARIANT: the two directions have the same numbers to the last bit, or build() refuses; the energy is the
//            engine's (CBString::energy) at a block's edge; the walk is the engine's own step under the
//            felt's law, so its books balance: H+ - H = T reaction end_speed - dissipated - felt, with both
//            losses never negative; the audio-path functions never allocate, lock or call the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  test: test_pair_string.cpp ("one body for both directions": the numbers and the energy against
//            the engine's string, the refusals; "the walk's books": the balance, free and under a felt, and
//            the walk against the blocks); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests
//            wherever the compiler has it.
// SEE:       pair_string.hpp and junctions/pair_damper.hpp (the blocks that are made from these numbers);
//            pair_state.hpp (a state of both directions); block_partials.hpp (the frame of a state, the
//            formula of the energy); cb_string.hpp (the string: its end's mass and spring, the felt's
//            points); junctions/substep.hpp (the end's own equation, and small steps inside a sample).
//
// A string of the piano is two strings to the engine, one for each direction of its motion (CBString). Their
// numbers are the same: the pitch, the losses, the weights at the bridge and under the damper. So the tables
// of its blocks are made once and serve both directions (pair_string.hpp). This object is where those numbers
// come from, and where it is checked that the two really are the same.
//
//   m_n, k_n   a partial's mass [kg] and stiffness [N/m]
//   M_n        its inertial coupling to the string's end [kg]
//   S, K_bb    the mass that the partials leave at the end [kg]; the end's spring [N/m]
//   w_pn       the weight of partial n at point p of the felt
//   psi_pj     how much of the end's speed point p hears in small step j of a sample
//
// What of a string belongs to nobody's block. The tables of a block hold what the partials push on the row,
// M_n (v_n+ - v_n) / T summed. The end itself pulls as well, by its bare mass and by its spring. For whoever
// solves the bridge that is one number, Z d, for the sample of a move d, and one spring, K_bb:
//
//   Z = S / T + K_bb T / 4 + sum_n (M_n^2 / m_n) (1 - A_vv,n) / (2 T)
//
// with A_vv how much of a partial's speed is left after a sample: of the jump that half a move gives it, the
// partial hands the rest back to the end within the sample.
//
// The walk. Inside a block nobody knows the state (that is what a block saves), so nobody can say what the
// string lost there and when. The walk can: it goes through the same block one small step after the other, on
// a copy of the state, and finds the felt's pulls from the partials themselves. It costs some tens of times
// what the block costs. Tests use it, and whoever wants to know where the energy went.
//
// Not here: any table of a block; the row, and what else hangs on it; how hard the damper presses.

#include <array>
#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/resonators/block_touch.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// A string by its numbers, the same ones for both directions: the overview at the top of this file.
///
/// Life cycle: init from an arena, build from the two prepared strings; again after every change of theirs.
/// It owns no memory: its columns are views of the arena, which must outlive it, and so must this object
/// outlive what was made from its source() and felt(). One thread at a time for the walk; everything else
/// that is const from any thread.
class PairBody : private BlockPartials {
 public:
  /// Most points of a damper's felt.
  static constexpr int kMostPoints = 2;

  /// An uninitialized body (partials() 0) until init.
  PairBody() noexcept = default;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials; 0 for none.
  static std::size_t required_bytes(int partials) noexcept {
    return partials < 1
               ? 0
               : carved_bytes(partials, 0) + static_cast<std::size_t>(kMostPoints) *
                                                 Arena::bytes_for<double>(static_cast<std::size_t>(partials));
  }
  /// Carves the columns from the arena, all zero. invalid_argument for partials < 1 (the arena untouched),
  /// out_of_memory if they do not fit; after a failure the body is uninitialized. Plan time.
  Status init(Arena& arena, int partials) noexcept;
  /// Takes the numbers of a string whose directions are `up` and `across`, and which takes `steps` small
  /// steps in a sample of `sample_s` seconds (1 at the host's rate; K for a sub-stepped key's). Its end moves
  /// with its row (weight 1). If the string has a damper, the strings' dashpots say where the felt lies;
  /// whether they are engaged does not matter.
  ///
  /// invalid_argument, changing nothing, unless both are prepared, have partials() modes and agree in every
  /// number to the last bit; steps and sample_s are what a step can have (1 to CBString::kMaxSteps, with a
  /// felt 1 to kMaxTouchSteps; positive and finite); and every point of the felt keeps its touches
  /// (CBString::keeps). Plan time.
  Status build(const CBString<double>& up, const CBString<double>& across, int steps,
               double sample_s) noexcept;

  // ---------------------------------------------------------------------------------------------------------
  // The numbers, for the makers of tables and for whoever solves the row
  // ---------------------------------------------------------------------------------------------------------

  using BlockPartials::built;
  using BlockPartials::partials;
  /// M_n / m_n: how much of its end's speed partial n takes; and k_n [N/m].
  using BlockPartials::share;
  using BlockPartials::stiffness;
  /// The partials and the string's place in the sample. A view of this object's own columns.
  using BlockPartials::source;
  /// The points of the damper's felt: 0 for a string that has none.
  [[nodiscard]] int points() const noexcept { return points_; }
  /// String and felt as the makers of touched strings' tables take them (OwnPartials::build,
  /// PairDamper::build). `places` is points(): 0 is nothing that these can be made for.
  [[nodiscard]] TouchSource felt() const noexcept {
    TouchSource source;
    source.partials = &source_;
    source.places = points_;
    for (std::size_t p = 0; p < static_cast<std::size_t>(points_); ++p)
      source.weight[p] = at_[p], source.lever[p] = lever_[p];
    return source;
  }
  /// Z [kg/s]: how much more the string pulls on its row in the very sample in which the row's speed changes
  /// by one (the overview). Neither a hammer nor a damper changes it.
  [[nodiscard]] double first_answer() const noexcept { return first_answer_; }
  /// K_bb [N/m]: the end's spring.
  [[nodiscard]] double spring() const noexcept BDSM_NONBLOCKING { return k_bb_; }

  // ---------------------------------------------------------------------------------------------------------
  // Energy
  // ---------------------------------------------------------------------------------------------------------

  /// The energy [J] of the motion in one direction (0 up and down, 1 across), of the state `state` by the
  /// free partials (pair_state.hpp) at a block's edge, with the string's end at place u_b [m] and speed v_b
  /// [m/s]. O(partials); not for every sample.
  [[nodiscard]] double energy(const double* state, int direction, double u_b,
                              double v_b) const noexcept BDSM_NONBLOCKING {
    return stored([=](int n) noexcept BDSM_NONBLOCKING { return state[pair_place(n) + direction]; },
                  [=](int n) noexcept BDSM_NONBLOCKING { return state[pair_speed(n) + direction]; }, u_b,
                  v_b);
  }
  /// The part of energy() that the end holds by itself, the partials at rest as seen from it [J].
  using BlockPartials::end_energy;

  // ---------------------------------------------------------------------------------------------------------
  // The walk
  // ---------------------------------------------------------------------------------------------------------

  /// The walk begins at one direction of the state `state`.
  void begin_walk(const double* state, int direction) noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < partials_; ++n) {
      const auto i = static_cast<std::size_t>(n);
      walk_q_[i] = state[pair_place(n) + direction];
      walk_v_[i] = state[pair_speed(n) + direction];
    }
  }
  /// Its next sample, in which the row's speed changes by `move` [m/s] and the felt lies on the string with
  /// the strength `strength` >= 0 [kg/s]. u_b [m] and v_b [m/s], the end's place and speed, go along. O(small
  /// steps times partials).
  BlockWalk walk(double move, double strength, double& u_b, double& v_b) noexcept BDSM_NONBLOCKING;
  using BlockPartials::walk_energy;
  using BlockPartials::walk_position;
  using BlockPartials::walk_velocity;
  /// How far the walk's state lies from one direction of `state`: the square root of the energy of the
  /// difference over the energy of that state's partials (0 if they are at rest).
  [[nodiscard]] double walk_apart(const double* state, int direction) const noexcept BDSM_NONBLOCKING;

 private:
  /// Per point: the weight of every partial, w_pn.
  std::array<std::span<double>, kMostPoints> at_{};
  /// Per point: psi_pj in each small step of a sample.
  std::array<std::array<double, kMaxTouchSteps>, kMostPoints> lever_{};
  /// Per point: how much it gives way to a push at once, Y_p = sum_n w_pn^2 y0_n [m/(N s)].
  std::array<double, kMostPoints> give_{};
  double first_answer_ = 0.0;  ///< first_answer()
  int points_ = 0;             ///< points()
};

}  // namespace bdsm
