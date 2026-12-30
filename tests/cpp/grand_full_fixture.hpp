#pragma once
// -- Tests / the full soundboard under the small grand: its made block table --------------------------------
// OBJECT:    the table in blocks of a soundboard for the four keys of grand_live_fixture.hpp, as GrandPiano's
//            use_full_board() takes it (full_board_for, full_board); and the mark by which a table is known
//            for a given live board's (of_one_board).
// INVARIANT: it numbers the strings as the made live board does (grand_live::board_for), from the bass on, so
//            the engine plays on the two as on one board. They have nothing else in common: every other
//            number is made up. The bytes are the same in every run of a program.
// ENFORCED:  by construction; test: test_full_grand.cpp ("refusals" has boards that do not fit together).
// SEE:       made_loop_table.hpp (what is in such a table); grand_live_fixture.hpp (the small live board and
//            the keys); test_full_grand.cpp and tests/plugin (the users).
//
// What such a board does. Its strings hardly feel it (MadeLoop's `coupling`), so they ring on almost as on a
// stone, and whatever the board's made-up numbers are, they stay strings. What the microphones hear is the
// strings' force on the bridges, through filters of their own. So the sound is a piano's of four keys, about
// as loud as on the small live board, and that is all that the cases need: whatever goes wrong between the
// piano's blocks, the host's buffers and the threads can be heard in it.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "engine_fixture.hpp"
#include "grand_live_fixture.hpp"
#include "made_loop_table.hpp"

namespace bdsmtest::grand_full {

/// The file of a made block table for this sample rate, with a place for every string that these keys, the
/// lowest first, have on that piano (seed: which one). Small: 32 points, and 86 modes in three bands, two
/// more than a made live board has. `metal`: its strings' ends have a third direction, along the string, and
/// 16 points more for it, so that they have the metal in the bass.
inline std::vector<std::byte> full_board_for(std::span<const int> notes,
                                             double rate_hz = bdsmtest::engine::kFs, std::uint64_t seed = 5,
                                             bdsm::PianoModel model = bdsm::PianoModel::grand_211,
                                             bool metal = false) {
  const bdsm::PianoSpec spec = bdsm::default_piano_spec(rate_hz, model);
  bdsmtest::MadeLoop::Size size;
  size.rate_hz = rate_hz, size.low_note = notes.front();
  size.strings.assign(static_cast<std::size_t>(notes.back() - notes.front() + 1), 0);
  for (const int note : notes)
    size.strings[static_cast<std::size_t>(note - notes.front())] =
        spec.keys[note - bdsm::PianoSpec::kLowestNote].key.unison;
  size.directions = metal ? 3 : 2;
  size.points = metal ? 48 : 32, size.mics = 2, size.coupling = 1e-2;
  size.bands = {{6, 8, {5, 4}}, {8, 6, {12, 12, 12}}, {9, 6, {14, 14, 13}}};
  bdsmtest::MadeLoop made(size, seed);
  REQUIRE(made.status == bdsm::Status::ok);
  return std::move(made.file);
}
/// The one that most cases play on.
inline const std::vector<std::byte>& full_board() {
  static const std::vector<std::byte> file = full_board_for(bdsmtest::grand_live::kNotes);
  return file;
}
/// And one with the metal in the bass.
inline const std::vector<std::byte>& metal_board() {
  static const std::vector<std::byte> file = full_board_for(
      bdsmtest::grand_live::kNotes, bdsmtest::engine::kFs, 5, bdsm::PianoModel::grand_211, true);
  return file;
}

/// The table `full` as if it were of the soundboard that the live board's table `live` was made from: its
/// first modes have the frequencies of that one's, which is how FullGrand::misfit() knows it. Nobody plays by
/// these numbers (the modes' steps are others), so it sounds as before.
inline std::vector<std::byte> of_one_board(std::vector<std::byte> full, std::span<const std::byte> live) {
  bdsm::ModeTable whole, small;
  REQUIRE((whole.open(full) == bdsm::Status::ok && small.open(live) == bdsm::Status::ok));
  const bdsm::TableArray to = whole.find("mode.freq_hz"), from = small.find("mode.freq_hz");
  REQUIRE((from.first != nullptr && from.rows <= to.rows));
  std::memcpy(full.data() + (to.first - full.data()), from.first, from.rows * sizeof(double));
  return full;
}

}  // namespace bdsmtest::grand_full
