#pragma once
// -- Tests / microphone files for a made live board: the two of them, as bytes ------------------------------
// OBJECT:    MicBytes, the two files of the movable microphones for a live board that a test has made up
//            (MadeLive with its usual points), ready to be mapped or written to a disk.
// INVARIANT: they carry that board's fingerprint and its 34 points, so that GrandMicrophones::misfit() takes
//            them for it and for no other; the numbers are the same in every run.
// ENFORCED:  test: test_grand_microphones.cpp ("refusals").
// SEE:       mic_files_fixture.hpp (the small piano in them); made_live_board.hpp (the board);
//            test_grand_microphones.cpp and tests/plugin/test_plugin_mics.cpp (the users).

#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include "bdsm/tables/sha256.hpp"

#include "made_table.hpp"
#include "mic_files_fixture.hpp"

namespace bdsmtest {

/// The files (the overview): the small piano of mic_files_fixture.hpp, with the 34 points of a MadeLive and a
/// random share for each of them in the 48 patterns. A pattern moves the points of one run.
struct MicBytes {
  /// For the live board whose table's file is `live`. `bent`: of the piano whose board has a bent side.
  explicit MicBytes(const std::vector<std::byte>& live, bool bent = false) {
    mic_fixture::MadeFiles made(61, bent);
    std::mt19937 rng(23);
    std::normal_distribution<double> d;
    const auto of_run = [this](int p, std::size_t k) { return p >= run[k] && p < run[k + 1]; };
    for (int p = 0; p < run.back(); ++p)
      for (std::size_t q = 0; q < kPatterns; ++q) weight.push_back(of_run(p, q % 4) ? d(rng) : 0.0);
    const bdsm::Sha256 mark = bdsm::sha256(live);
    for (MadeTable* const t : {&made.board, &made.air})
      t->bytes("microphones.board", std::vector<std::uint8_t>(mark.begin(), mark.end()));
    made.board.numbers("run.first", run.size(), 1, std::vector<double>(run.begin(), run.end()));
    made.board.numbers("pattern.weight", static_cast<std::size_t>(run.back()), kPatterns, weight);
    board = made.board.file(), air = made.air.file();
  }
  static constexpr std::size_t kPatterns = 48;  ///< the small piano's
  std::vector<int> run{0, 4, 17, 21, 34};       ///< where each run of points begins: MadeLive::Size's
  std::vector<double> weight;                   ///< [points][patterns]
  std::vector<std::byte> board, air;            ///< the files
};

}  // namespace bdsmtest
