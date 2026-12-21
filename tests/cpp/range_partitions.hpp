#pragma once
// -- Tests / range_partitions: the partitions of a string's slots and ports that the range tests run --------
// OBJECT:    Span, a range [begin, end) of slots or of ports; partition(n, L, mask), the partition of
//            [0, n) into consecutive ranges of whole pieces of L (the last piece partial when L does not
//            divide n) that the bits of mask cut; every_mask and random_masks, the masks a test runs.
// INVARIANT: partition's ranges are consecutive, cover [0, n) and start on a multiple of L; c pieces
//            have 2^(c - 1) partitions, mask 0 to 2^(c - 1) - 1, each given once by every_mask(c);
//            random_masks follows its seed alone.
// ENFORCED:  test: the range tests that use them count the partitions they ran and check the counts
//            (test_mode_ranges.cpp's check_range_set, test_string_ranges.cpp's tallies), so a loop that
//            ran none fails.
// SEE:       mode_kernels.hpp ("The range form": mode ranges start on a chunk; the last may end in the
//            scalar tail); string_layout.hpp and modal_bank.hpp ("The range form").
//
// Moved here from test_mode_ranges.cpp unchanged when test_string_ranges.cpp came to run the same
// partitions on whole strings. For mode ranges L is the kernels' chunk, lanes_for<P>(): every range
// starts on a chunk, as the kernels require, and only the last may end in the scalar tail; for port
// ranges L is 1. In an unnamed namespace, as the fixtures it came from: each test file that includes it
// has its own copy.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace {

/// A range [begin, end) of slots or of ports.
struct Span {
  std::size_t begin = 0;  ///< the first slot or port
  std::size_t end = 0;    ///< one past the last
};

/// The partition of [0, n) into consecutive ranges given by mask. The pieces are [b L, (b + 1) L)
/// and, when n is not a multiple of L, the last partial piece (the scalar tail); bit b of mask set
/// cuts between piece b and piece b + 1, so c pieces have 2^(c - 1) partitions. For mode ranges L
/// is the kernels' chunk, so every range starts on a chunk and only the last may end in the tail;
/// for port ranges L is 1.
inline std::vector<Span> partition(std::size_t n, std::size_t L, std::uint64_t mask) {
  std::vector<Span> out;
  const std::size_t pieces = (n + L - 1) / L;
  std::size_t begin = 0;
  for (std::size_t b = 0; b < pieces; ++b) {
    const std::size_t end = std::min(n, (b + 1) * L);
    if (b + 1 == pieces || ((mask >> b) & 1u) != 0) {
      out.push_back({begin, end});
      begin = end;
    }
  }
  return out;
}

/// Pieces of [0, n) in chunks of L, the last one partial when L does not divide n.
inline std::size_t pieces_of(std::size_t n, std::size_t L) { return (n + L - 1) / L; }

/// Every partition of c pieces: the masks 0 to 2^(c - 1) - 1.
inline std::vector<std::uint64_t> every_mask(std::size_t c) {
  std::vector<std::uint64_t> out;
  for (std::uint64_t m = 0; m < (std::uint64_t{1} << (c - 1)); ++m) out.push_back(m);
  return out;
}

/// The whole range (mask 0), one range per piece, and `count` random partitions of c pieces.
inline std::vector<std::uint64_t> random_masks(std::size_t c, int count, std::uint64_t seed) {
  std::mt19937_64 rng(seed);
  const std::uint64_t all = (std::uint64_t{1} << (c - 1)) - 1;
  std::vector<std::uint64_t> out = {0, all};
  for (int i = 0; i < count; ++i) out.push_back(rng() & all);
  return out;
}

}  // namespace
