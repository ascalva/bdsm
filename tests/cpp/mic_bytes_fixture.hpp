#pragma once
// -- Tests / microphone files for a made live board: the two of them, as bytes ------------------------------
// OBJECT:    MicBytes, the two files of the movable microphones for a live board that a test has made up
//            (MadeLive with its usual points), ready to be mapped or written to a disk.
// INVARIANT: they carry that board's fingerprint and its 34 points, so that GrandMicrophones::misfit() takes
//            them for it and for no other; the numbers are the same in every run, and those for two
//            directions of the strings' ends the same with and without the third one.
// ENFORCED:  test: test_grand_microphones.cpp ("refusals").
// SEE:       mic_files_fixture.hpp (the small piano in them); made_live_board.hpp (the board);
//            test_grand_microphones.cpp and tests/plugin/test_plugin_mics.cpp (the users).

#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"
#include "bdsm/tables/sha256.hpp"

#include "made_table.hpp"
#include "mic_files_fixture.hpp"

namespace bdsmtest {

/// The files (the overview): the small piano of mic_files_fixture.hpp, with the 34 points of a MadeLive and a
/// random share for each of them in the 48 patterns. A pattern moves the points of one run.
///
/// With `three` they also know what the strings pull along themselves: 32 patterns, whose 16 points lie on
/// two runs of their own, and which four of these points each string's end pushes. For such a piano the file
/// has to say this for the other two directions as well, and says what the live board's own table says.
struct MicBytes {
  /// For the live board whose table's file is `live`. `bent`: of the piano whose board has a bent side.
  /// `three`: with the pulls along the strings.
  explicit MicBytes(const std::vector<std::byte>& live, bool bent = false, bool three = false) {
    using Along = mic_fixture::MadeFiles::Along;
    mic_fixture::MadeFiles made(61, bent, three ? Along::too : Along::none);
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
    if (three) put_ends(made.board, live);
    board = made.board.file(), air = made.air.file();
  }
  static constexpr std::size_t kPatterns = 48;  ///< the small piano's
  static constexpr std::size_t kAlong = 32;     ///< and those along the strings
  std::vector<int> run{0, 4, 17, 21, 34};       ///< where each run of points begins: MadeLive::Size's
  std::vector<double> weight;                   ///< [points][patterns]
  std::vector<std::byte> board, air;            ///< the files

 private:
  /// The strings' ends of this live board, and their pulls along themselves, made up.
  static void put_ends(MadeTable& file, const std::vector<std::byte>& live) {
    bdsm::ModeTable table;
    bdsm::LiveBoard small;
    REQUIRE(table.open(live) == bdsm::Status::ok);
    bdsm::HeapArena room(bdsm::LiveBoard::required_bytes(table));
    REQUIRE(small.init(room, table, 48000.0) == bdsm::Status::ok);
    const auto strings = static_cast<std::size_t>(small.strings());
    std::vector<double> point, share;
    for (int end = 0; end < 2 * small.strings(); ++end)
      for (std::size_t k = 0; k < 4; ++k)
        point.push_back(small.reads(end).at[k]), share.push_back(small.reads(end).weight[k]);
    file.numbers("string.point", 2 * strings, 4, point);
    file.numbers("string.point_weight", 2 * strings, 4, share);

    std::mt19937 rng(29);
    std::normal_distribution<double> d;
    const std::vector<double> first{0.0, 6.0, 16.0};
    std::vector<double> weight, along_point, along_share;
    for (int p = 0; p < 16; ++p)
      for (std::size_t q = 0; q < kAlong; ++q) weight.push_back((p < 6) == (q % 2 == 0) ? d(rng) : 0.0);
    for (std::size_t s = 0; s < strings; ++s) {
      const int from = s < strings / 4 ? static_cast<int>(s % 3) : 6 + static_cast<int>(s % 7);
      for (int k = 0; k < 4; ++k) along_point.push_back(from + k), along_share.push_back(0.25 + 0.1 * d(rng));
    }
    file.numbers("along.first", first.size(), 1, first);
    file.numbers("along.weight", 16, kAlong, weight);
    file.numbers("along.point", strings, 4, along_point);
    file.numbers("along.point_weight", strings, 4, along_share);
  }
};

}  // namespace bdsmtest
