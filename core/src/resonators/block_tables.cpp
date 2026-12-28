// -- Resonators / block tables: the numbers of a string's block, with 32 digits, rounded once -----------
// OBJECT:    make_block_tables: from a bank's coefficients the columns that block_kernels.hpp reads, and
//            the string's answers to the bridge's moves inside a block.
// INVARIANT: every number is worked out in la::Dd and rounded to double once, at the end; places beyond
//            the last partial stay zero.
// ENFORCED:  test: test_block_strings.cpp ("a block is the string's own step taken B times", "the tables
//            are the exact numbers rounded once"); structural (put_partial() is the only way into the table).
// SEE:       block_tables.hpp (the formulas and their derivation); block_kernels.hpp (the columns, and why
//            slow partials hold others); ADR-0017 A.1, A.3; la/dd.hpp.
//
// Per partial, in this order: its sample (sample_step in block_maps.hpp: the bank's small step as a 2 x 2
// map, to the power K the sample's map A, what a move of the end leaves in the state, b, and what the state
// pushes, g); from these put_partial (block_maps.hpp) makes the recursion's two numbers, the map over the
// block and its companions, and last the partial's part of the answers, by letting b run through the block
// once.

#include "bdsm/resonators/block_tables.hpp"

#include <array>
#include <cstddef>
#include <span>

#include "bdsm/la/dd.hpp"

#include "block_maps.hpp"

namespace bdsm {

/// Declared in block_tables.hpp. The overview's steps, partial by partial.
template <int B>
int make_block_tables(const BlockSource& s, std::span<double> table, std::span<double, B> answers) noexcept {
  const std::size_t partials = s.mass.size();
  // 1. Which chunks go by differences: all up to the last one that holds a slow partial.
  const int slow = slow_chunks(partials, [&s](std::size_t i) noexcept { return sample_step(s, i).map; });

  std::array<la::Dd, static_cast<std::size_t>(B)> sums{};
  for (std::size_t i = 0; i < partials; ++i) {
    // 2. The sample: its map, what a move of the row leaves in the state, what the state pushes.
    const SampleStep x = sample_step(s, i);
    // 3. Its columns, and its part of the answers.
    const bool by_differences = static_cast<int>(i / kBlockLanes) < slow;
    put_partial(table, i, by_differences, x.map, x.bq, x.bv, x.gq, x.gv, sums);
  }
  for (std::size_t r = 0; r < static_cast<std::size_t>(B); ++r) answers[r] = sums[r].hi;
  return slow;
}

template int make_block_tables<8>(const BlockSource&, std::span<double>, std::span<double, 8>) noexcept;
template int make_block_tables<16>(const BlockSource&, std::span<double>, std::span<double, 16>) noexcept;
template int make_block_tables<32>(const BlockSource&, std::span<double>, std::span<double, 32>) noexcept;

}  // namespace bdsm
