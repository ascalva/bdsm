#pragma once
// -- Benchmarks / Ten keys: the chords of ten hard blows ----------------------------------------------------
// OBJECT:    kTenKeys, four chords of ten notes that two benchmarks strike at full force: in blocks
//            (BM_BlockKeys, bench_blocks.cpp) and by the engine's present step in the whole piano
//            (BM_PianoBlows, bench_piano.cpp).
// INVARIANT: ten different notes in each.
// ENFORCED:  by nothing: a list to read.
// SEE:       both benchmarks; ADR-0017 1 and 5.2 (what ten hard blows were expected to cost).
//
//   0    C2 to C6, two octaves to a hand
//   1    G3 to E4, the dearest: three strings each, hammers in small steps, and many partials
//   2    the ten highest, whose contacts last a millisecond or less
//   3    the ten lowest: one string or two, but the longest contacts

#include <array>

namespace bench {

inline constexpr std::array<std::array<int, 10>, 4> kTenKeys{
    {{36, 43, 48, 52, 55, 60, 64, 67, 72, 84},
     {55, 56, 57, 58, 59, 60, 61, 62, 63, 64},
     {99, 100, 101, 102, 103, 104, 105, 106, 107, 108},
     {21, 22, 23, 24, 25, 26, 27, 28, 29, 30}}};

}  // namespace bench
