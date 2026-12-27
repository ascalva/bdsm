#pragma once
// -- Resonators / pair state: a string's motion in both of its directions, side by side ---------------------
// OBJECT:    where the places and speeds of a string's partials lie when both directions in which it moves, up
//            and down and across, are kept together; and the way there from the two tables that hold one
//            direction each, and back.
// INVARIANT: the state is physical, for each partial and direction a place and a speed as seen from the
//            string's end, the same numbers as in a table of one direction (BlockPartials), to the last bit;
//            the places that fill up the last chunk are at rest.
// ENFORCED:  test: test_pair_damper.cpp ("there and back"); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       junctions/pair_damper.hpp (a string under a felt, stepped in this layout); block_partials.hpp
//            (one direction, and what its state means); simd/simd.hpp (factors: one coefficient for both).
//
// A string of the piano has the same partials in both directions: the same pitch, the same losses, the same
// weights at its ends and under its damper. Only the motion differs. So a register of two numbers can hold
// one partial's motion in both directions, and one coefficient, fetched once, multiplies both of them.
//
// For that the state lies by itself, apart from the coefficients. Partials come in chunks of eight, as in
// every table of strings in blocks, and a chunk of the state is 32 numbers:
//
//   place 0 up, place 0 across, place 1 up, ... place 7 across,   speed 0 up, speed 0 across, ... speed 7 across
//
// Not here: the coefficients, and every pass over them.

#include "bdsm/config.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/block_partials.hpp"

namespace bdsm {

/// The directions in which a string moves: up and down (0) and across (1).
inline constexpr int kPairDirections = 2;
/// Doubles in a chunk of the state: eight partials' places, then their speeds, each in both directions.
inline constexpr int kPairChunk = 2 * kPairDirections * kBlockLanes;

/// Where a state has partial n's place in direction 0; the one in direction 1 follows it.
[[nodiscard]] constexpr int pair_place(int n) noexcept BDSM_NONBLOCKING {
  return n / kBlockLanes * kPairChunk + kPairDirections * (n % kBlockLanes);
}
/// Where it has the partial's speed in direction 0; the one in direction 1 follows it.
[[nodiscard]] constexpr int pair_speed(int n) noexcept BDSM_NONBLOCKING {
  return pair_place(n) + kPairDirections * kBlockLanes;
}
/// Doubles in the state of a string of `partials` partials, the last chunk filled up.
[[nodiscard]] constexpr int pair_state_size(int partials) noexcept {
  return (partials + kBlockLanes - 1) / kBlockLanes * kPairChunk;
}

/// The state of a string whose directions stand in tables of their own, `up` and `across`, with as many
/// partials each, into state [pair_state_size]. Audio thread, at a block's edge.
inline void gather_pair(const BlockPartials& up, const BlockPartials& across,
                        double* state) noexcept BDSM_NONBLOCKING {
  const BlockPartials* const from[kPairDirections] = {&up, &across};
  for (int i = 0; i < up.chunks() * kPairChunk; ++i) state[i] = 0.0;
  for (int d = 0; d < kPairDirections; ++d)
    for (int n = 0; n < up.partials(); ++n) {
      state[pair_place(n) + d] = from[d]->position(n);
      state[pair_speed(n) + d] = from[d]->velocity(n);
    }
}
/// And back: into two tables of the same string. Audio thread, at a block's edge.
inline void scatter_pair(const double* state, BlockPartials& up,
                         BlockPartials& across) noexcept BDSM_NONBLOCKING {
  BlockPartials* const to[kPairDirections] = {&up, &across};
  for (int d = 0; d < kPairDirections; ++d) {
    for (int n = 0; n < up.partials(); ++n)
      to[d]->set_state(n, state[pair_place(n) + d], state[pair_speed(n) + d]);
    to[d]->still_the_rest();
  }
}

}  // namespace bdsm
