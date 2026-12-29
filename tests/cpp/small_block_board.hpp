#pragma once
// -- Tests / small block board: a soundboard of four keys, as files -----------------------------------------
// OBJECT:    the files small_board*.bdsmt of tests/cpp/data, read into memory: the whole table of a
//            soundboard with four keys, and what the Python tool makes of it for blocks of 32 samples at 48
//            and at 44.1 kHz; both once more with rows along the strings, at 48 kHz; and a wider board, three
//            of the small ones that the same strings join.
// INVARIANT: the bytes are the files'; a file that is not there or empty stops the test that asks for it.
// ENFORCED:  by construction. That the files are what the tool makes today: tests/python/test_blocks.py's
//            test_the_cores_small_board.
// SEE:       tests/python/small_block_board.py (what is on the board, and how to write the files anew);
//            bdsm/tables/loop_table.hpp (what a block table has in it).
//
// The four keys are 45, 60, 76 and 93, three strings each, all on the treble bridge. The board has eleven
// modes from 40 to 850 Hz and seven from 21.0 to 21.6 kHz, which are too high for 44.1 kHz: there a spring
// stands for them.
//
// The board with rows along the strings has the same modes and strings, and a third row for each of these: 36
// rows. Its sixteen points stand in three groups, six for up and down, six for across, four for along.
//
// The board has eight points only, and all rows read the same ones. Whoever plays a board has more to do:
// points that some rows read and others do not, bands beside bands. So there is a wide one, made here: three
// small boards side by side, which know nothing of each other, with 24 points, and the same strings, whose
// rows now read points here and there. It is a board like any other, for a row may read what it likes, as
// long as it pushes by the same weights.

#include <cstddef>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/tables/loop_table.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_table.hpp"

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

/// The small board's block table for one of its two sample rates, or the one with rows along the strings,
/// opened. It stays where it is: the views point into its own bytes.
struct SmallBlockBoard {
  std::vector<std::byte> file;  ///< the file
  bdsm::ModeTable table;        ///< its arrays
  bdsm::LoopTable loop;         ///< and what they are for

  /// The table for this rate, 48000 or 44100 [Hz]; along: with rows along the strings, for 48000 only.
  explicit SmallBlockBoard(int rate_hz, bool along = false)
      : file(data_file(along              ? "small_board_along_blocks_48k.bdsmt"
                       : rate_hz == 48000 ? "small_board_blocks_48k.bdsmt"
                                          : "small_board_blocks_44k.bdsmt")) {
    REQUIRE(table.open(file) == bdsm::Status::ok);
    REQUIRE(loop.open(table) == bdsm::Status::ok);
  }
  SmallBlockBoard(const SmallBlockBoard&) = delete;
  SmallBlockBoard& operator=(const SmallBlockBoard&) = delete;
};

/// Three small boards side by side under one set of strings (the overview), as a table. With `alone` no
/// string feels the own spring of another.
class WideBlockBoard {
 public:
  static constexpr std::size_t kCopies = 3;  ///< small boards

  std::vector<std::byte> file;  ///< the table as a file would have it
  bdsm::ModeTable table;        ///< its arrays
  bdsm::LoopTable loop;         ///< and what they are for

  /// The table for this rate, 48000 or 44100 [Hz].
  explicit WideBlockBoard(int rate_hz, bool alone = false) : file(made(SmallBlockBoard(rate_hz), alone)) {
    REQUIRE(table.open(file) == bdsm::Status::ok);
    REQUIRE(loop.open(table) == bdsm::Status::ok);
  }
  WideBlockBoard(const WideBlockBoard&) = delete;
  WideBlockBoard& operator=(const WideBlockBoard&) = delete;

 private:
  /// An array's numbers, row after row.
  static std::vector<double> numbers(const bdsm::TableArray& a) {
    std::vector<double> x;
    for (std::size_t i = 0; i < a.rows; ++i)
      for (std::size_t j = 0; j < a.cols; ++j) x.push_back(a.number(i, j));
    return x;
  }
  /// The copies one below the other.
  static std::vector<double> stacked(const bdsm::TableArray& a) {
    std::vector<double> x;
    for (std::size_t c = 0; c < kCopies; ++c)
      for (const double y : numbers(a)) x.push_back(y);
    return x;
  }
  /// The copies side by side, as each row of a microphone has them.
  static std::vector<double> in_a_row(const bdsm::TableArray& a) {
    std::vector<double> x;
    for (std::size_t i = 0; i < a.rows; ++i)
      for (std::size_t c = 0; c < kCopies; ++c)
        for (std::size_t j = 0; j < a.cols; ++j) x.push_back(a.number(i, j));
    return x;
  }
  /// The first modes of so many parts, and the end: those of the second copy go on where the first one's end.
  static std::vector<double> parts(const bdsm::TableArray& a) {
    std::vector<double> x = {0.0};
    for (std::size_t c = 0; c < kCopies; ++c)
      for (std::size_t i = 1; i < a.rows; ++i)
        x.push_back(static_cast<double>(c) * a.number(a.rows - 1) + a.number(i));
    return x;
  }
  /// Matrices over the points, each copy's on its own points.
  static std::vector<double> on_own_points(const bdsm::TableArray& a) {
    const std::size_t P = a.cols, wide = kCopies * P;
    std::vector<double> x(a.rows / P * wide * wide, 0.0);
    for (std::size_t m = 0; m < a.rows / P; ++m)
      for (std::size_t c = 0; c < kCopies; ++c)
        for (std::size_t p = 0; p < P; ++p)
          for (std::size_t q = 0; q < P; ++q)
            x[((m * wide) + c * P + p) * wide + c * P + q] = a.number(m * P + p, q);
    return x;
  }

  /// The file.
  static std::vector<std::byte> made(const SmallBlockBoard& small, bool alone) {
    const bdsm::ModeTable& t = small.table;
    const bdsm::LoopCounts& n = small.loop.counts();
    const auto one = [&](const char* name) { return t.find(name); };
    MadeTable out;
    // 1. What all copies share: the strings, the rate, the spring's step.
    for (const char* name :
         {"block.rate_hz", "block.samples", "string.arc_m", "spring.time_in", "spring.time_out",
          "spring.into", "spring.out", "spring.block_step", "spring.turn_per_s", "spring.resistance",
          "spring.lags", "spring.rest", "spring.swing", "mic.place_m", "mic.distance_m",
          "mic.row_acceleration", "mic.row_velocity"})
      out.numbers(name, one(name).rows, one(name).cols, numbers(one(name)));
    for (const char* name : {"string.note", "string.unison", "string.bridge"}) {
      std::vector<std::uint8_t> x;
      for (std::size_t i = 0; i < one(name).size(); ++i) x.push_back(one(name).byte(i));
      out.bytes(name, x);
    }
    // 2. What every copy has: modes and bands.
    for (const char* name :
         {"mode.freq_hz", "mode.decay_per_s", "mode.block_step", "mode.turn_per_s", "mode.into", "mode.out",
          "mode.course", "mode.resistance", "mode.hear_acceleration", "mode.hear_velocity", "band.patterns",
          "band.time_in", "band.time_out", "narrow.mix_in", "narrow.mix_out"})
      out.numbers(name, kCopies * one(name).rows, one(name).cols, stacked(one(name)));
    for (const char* name : {"mic.acceleration", "mic.velocity"})
      out.numbers(name, one(name).rows, kCopies * one(name).cols, in_a_row(one(name)));
    for (const char* name : {"band.first_mode", "narrow.first_mode"})
      out.numbers(name, kCopies * (one(name).rows - 1) + 1, 1, parts(one(name)));
    std::vector<std::uint8_t> band, patterns;
    for (std::size_t c = 0; c < kCopies; ++c)
      for (int j = 0; j < n.narrow; ++j) {
        band.push_back(static_cast<std::uint8_t>(static_cast<int>(c) * n.bands + small.loop.narrow(j).band));
        patterns.push_back(static_cast<std::uint8_t>(small.loop.narrow(j).patterns));
      }
    out.bytes("narrow.band", band);
    out.bytes("narrow.patterns", patterns);
    // 3. The points, each copy's own.
    const std::size_t P = static_cast<std::size_t>(n.points), wide = kCopies * P;
    for (const char* name : {"spring.points", "point.lags", "point.rest", "point.swing", "point.resistance"})
      out.numbers(name, one(name).rows / P * wide, wide, on_own_points(one(name)));
    for (std::size_t c = 0; c < kCopies; ++c)
      for (int b = 0; b < n.bands; ++b) {
        const bdsm::LoopBand& x = small.loop.band(b);
        const std::string name = "band" + std::to_string(static_cast<int>(c) * n.bands + b);
        std::vector<double> weight(wide * x.point_weight.cols, 0.0);
        for (std::size_t p = 0; p < P; ++p)
          for (std::size_t r = 0; r < x.point_weight.cols; ++r)
            weight[(c * P + p) * x.point_weight.cols + r] = x.point_weight.number(p, r);
        out.numbers(name + ".point_weight", wide, x.point_weight.cols, weight);
        out.numbers(name + ".mode_weight", x.mode_weight.rows, x.mode_weight.cols, numbers(x.mode_weight));
      }
    // 4. The rows: key k's first point is 5 k, or 3 further on across; each string of a key stands one point
    //    on, and reads between its second point and its third.
    std::vector<std::uint8_t> point;
    std::vector<double> weight, own;
    for (int r = 0; r < n.rows(); ++r) {
      const int s = r % n.strings, u = small.loop.unison(s);
      const double x = 0.2 + 0.25 * u;
      const double cubic[4] = {-x * (1 - x) * (2 - x) / 6, (1 + x) * (1 - x) * (2 - x) / 2,
                               x * (1 + x) * (2 - x) / 2, -x * (1 + x) * (1 - x) / 6};
      for (int i = 0; i < 4; ++i) {
        point.push_back(static_cast<std::uint8_t>(5 * (s / 3) + 3 * (r / n.strings) + u + i));
        weight.push_back(cubic[i]);
      }
      for (int w = 0; w < 3; ++w)
        own.push_back(
            alone && w != u
                ? 0.0
                : one("row.own_spring").number(static_cast<std::size_t>(r), static_cast<std::size_t>(w)));
    }
    out.bytes("row.point", static_cast<std::size_t>(n.rows()), 4, point);
    out.numbers("row.point_weight", static_cast<std::size_t>(n.rows()), 4, weight);
    out.numbers("row.own_spring", static_cast<std::size_t>(n.rows()), 3, own);
    return out.file();
  }
};

}  // namespace bdsmtest
