#pragma once
// -- Tests / small block board: a soundboard of four keys, as files -----------------------------------------
// OBJECT:    the three files small_board*.bdsmt of tests/cpp/data, read into memory: the whole table of a
//            soundboard with four keys, and what the Python tool makes of it for blocks of 32 samples at 48
//            and at 44.1 kHz.
// INVARIANT: the bytes are the files'; a file that is not there or empty stops the test that asks for it.
// ENFORCED:  by construction. That the files are what the tool makes today: tests/python/test_blocks.py's
//            test_the_cores_small_board.
// SEE:       tests/python/small_block_board.py (what is on the board, and how to write the files anew);
//            bdsm/tables/loop_table.hpp (what a block table has in it).
//
// The four keys are 45, 60, 76 and 93, three strings each, all on the treble bridge. The board has eleven
// modes from 40 to 850 Hz and seven from 21.0 to 21.6 kHz, which are too high for 44.1 kHz: there a spring
// stands for them.

#include <cstddef>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/tables/loop_table.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsmtest {

/// The bytes of a file in tests/cpp/data.
inline std::vector<std::byte> data_file(const std::string& name) {
  std::ifstream in(std::string(BDSM_TEST_DATA) + "/" + name, std::ios::binary);
  const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  INFO("tests/cpp/data/" << name);
  REQUIRE(!raw.empty());
  std::vector<std::byte> out(raw.size());
  std::memcpy(out.data(), raw.data(), raw.size());
  return out;
}

/// The small board's block table for one of its two sample rates, opened. It stays where it is: the views
/// point into its own bytes.
struct SmallBlockBoard {
  std::vector<std::byte> file;  ///< the file
  bdsm::ModeTable table;        ///< its arrays
  bdsm::LoopTable loop;         ///< and what they are for

  /// The table for this rate, 48000 or 44100 [Hz].
  explicit SmallBlockBoard(int rate_hz)
      : file(data_file(rate_hz == 48000 ? "small_board_blocks_48k.bdsmt" : "small_board_blocks_44k.bdsmt")) {
    REQUIRE(table.open(file) == bdsm::Status::ok);
    REQUIRE(loop.open(table) == bdsm::Status::ok);
  }
  SmallBlockBoard(const SmallBlockBoard&) = delete;
  SmallBlockBoard& operator=(const SmallBlockBoard&) = delete;
};

}  // namespace bdsmtest
