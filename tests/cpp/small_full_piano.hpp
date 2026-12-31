#pragma once
// -- Tests / small full piano: what a full piano of four keys is made from, and a piece for it --------------
// OBJECT:    what test_full_piano.cpp and test_full_player.cpp share: the small piano with its strings
//            and its board (Small), the board in blocks that it is played on (Tabled), half a second of
//            music in which a player does everything that a player can do (a_short_piece), and another in
//            which the keys are struck as hard as they can be (a_hard_piece).
// INVARIANT: a Small never changes: any number of pianos may be made from it.
// ENFORCED:  by construction.
// SEE:       full_piano_rig.hpp (the engine's side, and the score); small_block_board.hpp (the tables);
//            assemblies/full_piano.hpp.

#include <array>
#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/full_piano.hpp"
#include "bdsm/assemblies/loop_sources.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_board.hpp"
#include "bdsm/rt/arena.hpp"

#include "full_piano_rig.hpp"
#include "small_block_board.hpp"

namespace fullrig {

/// What all pianos of a case are made from: plan time is the dear part.
struct Small {
  double fs;
  std::unique_ptr<PianoSpec> spec;
  Strings strings;
  SmallBoard board;                          ///< the engine's
  std::array<bdsm::VirtualMicSpec, 2> mics;  ///< where the table's microphones stand
  explicit Small(double rate) : fs(rate), spec(small_piano(rate)), strings(*spec), board(rate) {
    for (int j = 0; j < 2; ++j) {
      const double* const place = board.board.mic_place_m(j);
      mics[at(j)] = {place[0], place[1], place[2]};
    }
  }
  /// The plan of a piano in blocks, with everything else as FullPianoPlan has it.
  [[nodiscard]] bdsm::FullPianoPlan plan() const {
    return {.piano = spec.get(), .table = &strings.table, .mics = mics};
  }
};

/// The board that is played, from the table for blocks.
struct Tabled {
  using Board = bdsm::LoopBoard;
  bdsmtest::SmallBlockBoard table;
  bdsm::HeapArena arena;
  Board board;
  explicit Tabled(const Small& small)
      : table(static_cast<int>(small.fs)), arena(Board::required_bytes(table.loop)) {
    REQUIRE(bdsm::LoopSources::fits(*small.spec, table.loop));
    REQUIRE(board.init(arena, table.loop) == Status::ok);
  }
};

/// Everything that a player does, in half a second: notes at any sample, two in one block; a key struck
/// again while its string still rings, and one while its hammer still flies; half a pedal; the left pedal
/// and the middle one.
inline Score a_short_piece() {
  return Score(
      {on(10, 45, 90),     on(41, 60, 70),     on(200, 76, 100),   on(263, 93, 110),   off(3000, 60),
       on(3017, 60, 100),  on(5000, 76, 80),   off(5040, 76),      on(5081, 76, 120),  cc(6000, 64, 127),
       off(6500, 45),      off(6500, 60),      off(6501, 76, 20),  off(6502, 93),      cc(9000, 64, 70),
       cc(10000, 64, 62),  cc(12000, 64, 0),   cc(13000, 67, 127), on(13500, 45, 100), on(13500, 60, 100),
       on(13531, 76, 100), cc(14000, 66, 127), off(15000, 45),     off(15000, 60),     off(15000, 76),
       on(16000, 93, 64),  on(16016, 76, 30),  cc(17000, 66, 0),   cc(17000, 67, 0),   off(18000, 93)});
}
/// Blows at full velocity, on all keys at once and on strings that ring, with the pedal down and halfway;
/// then the dampers, and two soft notes: strings that are loud, become quiet, and never were loud.
inline Score a_hard_piece() {
  return Score({on(10, 45, 127),   on(700, 60, 127),  on(710, 76, 127),  on(720, 93, 127), cc(2000, 64, 127),
                off(2100, 45),     off(2100, 60),     off(2100, 76),     off(2100, 93),    on(3000, 45, 127),
                on(4100, 60, 120), cc(6000, 64, 64),  on(6500, 45, 127), off(8000, 45),    off(8000, 60),
                cc(9000, 64, 0),   on(12000, 45, 40), on(12500, 76, 30), off(15000, 45),   off(15000, 76)});
}
/// Either is over, and most of it has died away, after so many blocks.
inline constexpr int kBlocks = 700;

}  // namespace fullrig
