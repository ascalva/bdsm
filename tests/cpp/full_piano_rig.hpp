#pragma once
// -- Tests / full piano rig: a small piano with a score, on the engine's full board and in blocks -----------
// OBJECT:    what the tests of the full piano share: a score of MIDI messages (Score), a piano with some
//            keys only (piano_of), the engine's own piano that plays the score sample by sample or on its
//            bridge in blocks (EnginePiano), the engine's full board of the small table (SmallBoard), and
//            what the forces on the bridges sound like on it (Radiator).
// INVARIANT: nothing here knows of the closed loop: these are the references. The engine's piano and the
//            radiator have the same board, mode for mode.
// ENFORCED:  by construction.
// SEE:       its users, test_case_ahead.cpp and test_full_piano.cpp; small_block_board.hpp (the tables);
//            assemblies/piano.hpp (the engine's piano, whose own tests hold it to its parts).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "small_block_board.hpp"

namespace fullrig {

using bdsm::PianoSpec;
using bdsm::Status;
inline constexpr int kB = 32;  ///< samples in a block
inline constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

// ===========================================================================================================
// What is played
// ===========================================================================================================

/// A MIDI message at a sample counted from the beginning.
struct Message {
  std::int64_t time = 0;
  std::array<std::uint8_t, 3> bytes{};
};
inline Message on(std::int64_t t, int note, int velocity) {
  return {t, {0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
inline Message off(std::int64_t t, int note, int velocity = 64) {
  return {t, {0x80, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
inline Message cc(std::int64_t t, int controller, int value) {
  return {t, {0xB0, static_cast<std::uint8_t>(controller), static_cast<std::uint8_t>(value)}};
}

/// Messages in the order of their times.
struct Score {
  std::vector<Message> all;
  Score(std::initializer_list<Message> list) : all(list) { sort(); }
  explicit Score(std::vector<Message> list) : all(std::move(list)) { sort(); }
  /// Those at one sample stay in the order in which they were written down.
  void sort() {
    std::stable_sort(all.begin(), all.end(),
                     [](const Message& a, const Message& b) { return a.time < b.time; });
  }
  /// What falls into the n samples from `start` on.
  [[nodiscard]] std::vector<bdsm::TimedMidi> in(std::int64_t start, int n) const {
    std::vector<bdsm::TimedMidi> some;
    for (const Message& m : all) {
      if (m.time < start || m.time >= start + n) continue;
      bdsm::TimedMidi t;
      t.offset = static_cast<std::int32_t>(m.time - start);
      t.size = 3;
      std::copy(m.bytes.begin(), m.bytes.end(), std::begin(t.bytes));
      some.push_back(t);
    }
    return some;
  }
};

/// The default piano with these notes only.
inline std::unique_ptr<PianoSpec> piano_of(std::initializer_list<int> notes, double fs) {
  auto spec = std::make_unique<PianoSpec>(bdsm::default_piano_spec(fs));
  for (int k = 0; k < PianoSpec::kKeys; ++k)
    spec->keys[k].present = std::find(notes.begin(), notes.end(), PianoSpec::kLowestNote + k) != notes.end();
  return spec;
}

/// The numbers of a piano's strings.
struct Strings {
  bdsm::HeapArena arena;
  bdsm::PianoStringTable table;
  explicit Strings(const PianoSpec& spec) : arena(bdsm::PianoStringTable::required_bytes(spec)) {
    REQUIRE(bdsm::make_piano_strings(spec, arena, table) == Status::ok);
  }
};

// ===========================================================================================================
// The engine's side
// ===========================================================================================================

/// The board with the notes 45, 60, 76 and 93, three strings each, as the engine has it: from the whole
/// table.
struct SmallBoard {
  std::vector<std::byte> file = bdsmtest::data_file("small_board.bdsmt");
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::FullBoard board;
  explicit SmallBoard(double fs) {
    REQUIRE(table.open(file) == Status::ok);
    arena = std::make_unique<bdsm::HeapArena>(bdsm::FullBoard::required_bytes(table, fs));
    REQUIRE(board.init(*arena, table, fs) == Status::ok);
  }
};
/// A piano for it: no high band and no network, which that board has not.
inline std::unique_ptr<PianoSpec> small_piano(double fs) {
  auto spec = piano_of({45, 60, 76, 93}, fs);
  spec->high_band = false;
  spec->fdn = false;
  return spec;
}

/// The modes of that board, awake: a port for each string's end up and down, then one for each across.
struct Bridge {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::TwoAxisBridge<double> bridge;
  Bridge(const bdsm::FullBoard& board, double fs) {
    const bdsm::BoardDescription d = board.description();
    arena = std::make_unique<bdsm::HeapArena>(bdsm::TwoAxisBridge<double>::required_bytes(d));
    REQUIRE(bridge.init(*arena, d, fs) == Status::ok);
    REQUIRE(bridge.board().set_sleep(0.0) == Status::ok);
  }
};

/// The pressure at two microphones under forces on all rows, sample by sample.
struct Radiator {
  Bridge modes;
  std::vector<double> force;                 ///< [row]: of one sample
  std::array<std::vector<double>, 2> heard;  ///< so far [Pa]
  Radiator(const bdsm::FullBoard& board, double fs)
      : modes(board, fs), force(at(2 * board.description().segments)) {}
  /// 32 samples of forces [row][32] [N]; nullptr: none.
  void block(const double* forces) {
    for (int m = 0; m < kB; ++m) {
      for (std::size_t r = 0; r < force.size(); ++r)
        force[r] = forces != nullptr ? forces[r * at(kB) + at(m)] : 0.0;
      modes.bridge.board().free_pass(nullptr);
      modes.bridge.board().apply(force.data());
      double p[bdsm::kMaxBoardMics] = {};
      modes.bridge.radiate(p);
      for (std::size_t j = 0; j < 2; ++j) heard[j].push_back(p[j]);
    }
  }
};

/// The engine's piano playing a score, and all that is heard of it so far: the board and the case apart.
struct EnginePiano {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::Piano<double>> piano = std::make_unique<bdsm::Piano<double>>();
  std::array<std::vector<double>, 2> board, knocks;  ///< [Pa], the case before case_gain
  /// On the board that comes with every spec.
  explicit EnginePiano(const PianoSpec& spec) {
    const std::size_t bytes = bdsm::Piano<double>::required_bytes(spec);
    REQUIRE(bytes > 0);
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    REQUIRE(piano->init(*arena, spec) == Status::ok);
  }
  /// On a full board.
  EnginePiano(const PianoSpec& spec, const Strings& strings, const bdsm::FullBoard& on) {
    const std::size_t bytes = bdsm::Piano<double>::required_bytes(spec, strings.table, on);
    REQUIRE(bytes > 0);
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    REQUIRE(piano->init(*arena, spec, strings.table, on) == Status::ok);
  }
  /// The next n samples.
  void play(const Score& score, int n) {
    const std::vector<bdsm::TimedMidi> now = score.in(piano->sample_time(), n);
    const std::size_t from = board[0].size();
    bdsm::PianoTelemetry tel;
    for (std::size_t j = 0; j < 2; ++j) {
      board[j].resize(from + at(n));
      knocks[j].resize(from + at(n));
      tel.board[j] = board[j].data() + from;
      tel.case_noise[j] = knocks[j].data() + from;
    }
    piano->process(now.data(), static_cast<int>(now.size()), nullptr, nullptr, n, &tel);
  }
};

/// The largest of |x|, and of |x - y| over as many as both have.
inline double largest(std::span<const double> x) {
  double most = 0.0;
  for (const double a : x) most = std::fmax(most, std::fabs(a));
  return most;
}
inline double apart(std::span<const double> x, std::span<const double> y) {
  REQUIRE(x.size() == y.size());
  double most = 0.0;
  for (std::size_t i = 0; i < x.size(); ++i) most = std::fmax(most, std::fabs(x[i] - y[i]));
  return most;
}

}  // namespace fullrig
