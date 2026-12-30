#pragma once
// -- Tests / a small grand on the live soundboard: what its two test files share ----------------------------
// OBJECT:    a piano of four keys on a made-up live board, as GrandPiano takes it (few_keys, board); the live
//            piano with nothing of the facade around it (Alone); a performance, and how it is played through
//            the instrument (performance, render).
// INVARIANT: Alone is built and played here, so what a case compares with owes nothing to grand_piano.cpp;
//            the numbers are the same in every run.
// ENFORCED:  by construction.
// SEE:       made_live_board.hpp (the board's numbers); engine_fixture.hpp (scores, and how one is played);
//            test_grand_piano_live.cpp and test_grand_microphones.cpp (the users).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge_pull.hpp"
#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "engine_fixture.hpp"
#include "made_live_board.hpp"

namespace bdsmtest::grand_live {

using bdsm::engine::GrandPiano;
using bdsmtest::engine::kFs;
using bdsmtest::engine::Stereo;
using bdsmtest::engine::Timed;
using LivePiano = GrandPiano::LivePiano;

/// The keys: one string, two, three, and one without a damper.
inline constexpr std::array<int, 4> kNotes{24, 36, 60, 100};

/// How many descriptions few_keys() has given: how many pianos were built from it.
inline int g_described = 0;

/// The default piano with those keys only, its microphones turned down: a made-up board is louder than a
/// piano, and the facade's limiter has to stay out of what is compared.
inline bdsm::PianoSpec few_keys(double fs) noexcept {
  ++g_described;
  bdsm::PianoSpec spec = bdsm::default_piano_spec(fs);
  spec.blocks = true;
  spec.mic_gain_per_pa *= 0.01;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
    spec.keys[k].present =
        std::find(kNotes.begin(), kNotes.end(), bdsm::PianoSpec::kLowestNote + k) != kNotes.end();
  return spec;
}

/// The file of a made live board (seed: which one) with a place for every string that these keys have on that
/// piano.
inline std::vector<std::byte> board_for(std::span<const int> notes, unsigned seed,
                                        bdsm::PianoModel model = bdsm::PianoModel::grand_211) {
  const bdsm::PianoSpec spec = bdsm::default_piano_spec(kFs, model);
  bdsmtest::MadeLive::Size size;
  size.note.clear(), size.unison.clear();
  for (const int note : notes)
    for (int i = 0; i < spec.keys[note - bdsm::PianoSpec::kLowestNote].key.unison; ++i) {
      size.note.push_back(static_cast<std::uint8_t>(note));
      size.unison.push_back(static_cast<std::uint8_t>(i));
    }
  return bdsmtest::MadeLive(seed, size).table().file();
}
/// The one that most cases play on.
inline const std::vector<std::byte>& board() {
  static const std::vector<std::byte> file = board_for(kNotes, 3);
  return file;
}

/// How long performance() is [samples].
inline constexpr std::uint64_t kPerformance = 5000;

/// A chord, the sustain pedal, a hammer thrown again, everything still at once, a start from rest.
inline std::vector<Timed> performance() {
  using bdsmtest::engine::cc;
  using bdsmtest::engine::note_off;
  using bdsmtest::engine::note_on;
  std::vector<Timed> s{note_on(0, 36, 70), note_on(5, 60, 60),    note_on(37, 100, 80), cc(300, 64, 127),
                       note_off(420, 60),  note_on(760, 60, 50),  note_on(800, 60, 70), cc(1300, 64, 0),
                       note_off(1301, 36), note_on(1500, 24, 80), cc(2600, 120, 0),     note_on(2700, 36, 60),
                       cc(2900, 67, 127),  note_on(3000, 60, 60), note_off(4000, 36)};
  bdsmtest::engine::sort_score(s);
  return s;
}

/// Messages as a piano without a facade takes them.
inline std::vector<bdsm::TimedMidi> messages(const std::vector<Timed>& score) {
  std::vector<bdsm::TimedMidi> events;
  for (const Timed& t : score) {
    bdsm::TimedMidi m;
    m.offset = static_cast<std::int32_t>(t.t);
    m.size = static_cast<std::uint8_t>(t.size);
    std::copy(t.b.begin(), t.b.end(), m.bytes);
    events.push_back(m);
  }
  return events;
}

/// The live piano with nothing around it, as GrandPiano describes it, on the board in `file`.
struct Alone {
  explicit Alone(const std::vector<std::byte>& file) : spec(few_keys(kFs)) {
    spec.high_band = spec.fdn = false;
    spec.board_ahead = GrandPiano::kBlocksAhead, spec.board_participants = 1;
    spec.mic_gain_per_pa *= GrandPiano::kLiveLevel;
    REQUIRE(table.open(file) == bdsm::Status::ok);
    of_board = std::make_unique<bdsm::HeapArena>(bdsm::LiveBoard::required_bytes(table));
    REQUIRE(live.init(*of_board, table, kFs) == bdsm::Status::ok);
    bdsm::BridgePull pull;
    REQUIRE(bdsm::tune_on_board(spec, live, pull) == bdsm::Status::ok);
    bdsm::HeapArena of_strings(bdsm::PianoStringTable::required_bytes(spec));
    bdsm::PianoStringTable strings;
    REQUIRE(bdsm::make_piano_strings(spec, of_strings, strings) == bdsm::Status::ok);
    arena = std::make_unique<bdsm::HeapArena>(LivePiano::required_bytes(spec, strings, live));
    piano = std::make_unique<LivePiano>();
    REQUIRE(piano->init(*arena, spec, strings, live) == bdsm::Status::ok);
  }
  bdsm::PianoSpec spec;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> of_board, arena;
  bdsm::LiveBoard live;
  std::unique_ptr<LivePiano> piano;
};

/// The performance through a prepared instrument in blocks of `block` samples.
inline Stereo render(GrandPiano& grand, int block = 256) {
  const Stereo side{std::vector<float>(kPerformance), std::vector<float>(kPerformance)};
  const auto nothing = [](int /*n*/) {};
  return bdsmtest::engine::play(grand, performance(), side, [block] { return block; }, nothing, nothing);
}

/// The same samples, bit for bit, on both channels, and something to hear.
inline void check_same(const Stereo& a, const Stereo& b) {
  CHECK(bdsmtest::engine::first_difference(a.l, b.l) == b.l.size());
  CHECK(bdsmtest::engine::first_difference(a.r, b.r) == b.r.size());
  float peak = 0.0F;
  for (const float x : b.l) peak = std::max(peak, std::fabs(x));
  INFO("the loudest sample " << peak);
  CHECK((peak > 1e-4F && peak < 0.8F));
}

}  // namespace bdsmtest::grand_live
