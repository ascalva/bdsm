#pragma once
// -- Tests / live piano fixture: a piano of twelve keys on a made-up live board -----------------------------
// OBJECT:    what test_piano_live.cpp and test_live_microphones.cpp share: a made live board for a piano's
//            strings (Made), pianos on it (OnLiveBoard, Live) and their specs (live_of).
// INVARIANT: every piano stands on the same board, made for kTwelve's keys, whichever of them it has.
// ENFORCED:  by construction.
// SEE:       made_live_board.hpp (the board); piano_jobs_fixture.hpp (the pianos' buffers and scripts).

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_live_board.hpp"
#include "piano_jobs_fixture.hpp"

namespace bdsmtest::live_piano {

using namespace bdsmtest::piano_jobs;  // NOLINT(google-build-using-namespace): it builds on that fixture
using bdsm::Status;

/// A made live board at 48 kHz for the default piano's strings on these keys.
struct Made {
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> memory;
  bdsm::LiveBoard board;

  Made(unsigned seed, MadeLive::Size size, std::initializer_list<int> notes) {
    const auto spec = piano_of(notes, 0);
    size.note.clear(), size.unison.clear();
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      for (int i = 0; spec->keys[k].present && i < spec->keys[k].key.unison; ++i)
        size.note.push_back(static_cast<std::uint8_t>(bdsm::PianoSpec::kLowestNote + k)),
            size.unison.push_back(static_cast<std::uint8_t>(i));
    file = MadeLive(seed, std::move(size)).table().file();
    REQUIRE(table.open(file) == Status::ok);
    memory = std::make_unique<bdsm::HeapArena>(bdsm::LiveBoard::required_bytes(table));
    REQUIRE(board.init(*memory, table, 48000.0) == Status::ok);
  }
};

/// How these tests' pianos are built: on the board for kTwelve's keys, whichever of them they have.
struct OnLiveBoard {
  using T = double;
  using Piano = bdsm::Piano<double, bdsm::LiveBodyAhead>;
  static const bdsm::LiveBoard& board() {
    static const Made made(3, MadeLive::Size{}, kTwelve);
    return made.board;
  }
  /// f(strings) with the strings' table of `spec`.
  template <class F>
  static auto with_strings(const bdsm::PianoSpec& spec, F&& f) {
    bdsm::HeapArena arena(bdsm::PianoStringTable::required_bytes(spec));
    bdsm::PianoStringTable strings;
    REQUIRE(bdsm::make_piano_strings(spec, arena, strings) == Status::ok);
    return f(strings);
  }
  static std::size_t required_bytes(const bdsm::PianoSpec& spec) {
    return with_strings(spec, [&](const auto& s) { return Piano::required_bytes(spec, s, board()); });
  }
  static Status init(Piano& piano, bdsm::Arena& arena, const bdsm::PianoSpec& spec) {
    return with_strings(spec, [&](const auto& s) { return piano.init(arena, spec, s, board()); });
  }
};
using Live = TwinOn<OnLiveBoard>;

/// A live piano's spec: in blocks, the passes `ahead` blocks ahead, for so many threads in both groups.
inline std::unique_ptr<bdsm::PianoSpec> live_of(std::initializer_list<int> notes, int ahead, int threads = 0,
                                                int beside = 0) {
  auto spec = blocks_of(notes, threads);
  spec->high_band = spec->fdn = false;
  spec->board_ahead = ahead, spec->board_participants = beside;
  return spec;
}

}  // namespace bdsmtest::live_piano
