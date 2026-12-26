#pragma once
// -- Bench / bdsm_threads: the whole piano on the live board, on two groups of threads ---------------------
// OBJECT:    LivePianoLoad, the default piano of 88 keys on a live soundboard of ADR-0012 at the real one's
//            size, played by MIDI through the process() that a plug-in calls: its strings in blocks of
//            sixteen samples, shared by the first pool's threads and the caller, and its passes over the
//            board's modes ahead of them on the second pool.
// INVARIANT: the engine's own code on a made-up table (tests/cpp/made_live_board.hpp) whose sizes are the
//            real one's; every run begins with the piano at rest and the same notes; the threads change no
//            bit of the sound, only when it is ready.
// ENFORCED:  test: ctest's bdsm_threads_smoke; test_piano_live.cpp (the bits); review: report only.
// SEE:       main.cpp ("live"); loads.hpp (the plays); board.hpp (the board by itself); crew.hpp (the two
//            pools); assemblies/piano.hpp ("The live board"); junctions/cluster_chunks_job.hpp (how a sample
//            is shared); ADR-0012 7 and 9 (the time there is).
//
// Why a made-up board. The real table is computed from the geometry by tools that take hours, and is no part
// of the repository. What a sample costs depends on how many modes, patterns, rows and strings there are and
// not on the numbers, so a board of random ones with those sizes stands in for it. It does not sound like a
// piano, and nothing here listens to it.

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "bdsm_threads/crew.hpp"
#include "bdsm_threads/loads.hpp"
#include "made_live_board.hpp"

namespace bdsmbench {

/// A live piano of all keys (the overview), for any play and any two pools.
class LivePianoLoad {
 public:
  /// The threads of a run.
  struct Threads {
    int strings = 1;  ///< that share a sample, the caller among them; 1: it goes alone
    int beside = 0;   ///< workers for the board's passes; 0: the caller makes them itself
    [[nodiscard]] auto operator<=>(const Threads&) const = default;
  };
  static constexpr int kMostStrings = 8;  ///< of the first group, at most
  static constexpr int kMostBoard = 6;    ///< participants of the second one, at most, the caller among them

  /// The piano with its board's passes `ahead` blocks of four samples ahead of the strings, 1 or 2.
  explicit LivePianoLoad(int ahead) {
    const auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(PianoMessages::kFs));
    spec->high_band = spec->fdn = false;  // the board has its own modes for what these stand for
    spec->sleep = false;                  // at rest it is to be measured awake
    spec->blocks = true;
    spec->max_participants = kMostStrings;
    spec->board_ahead = ahead, spec->board_participants = kMostBoard;
    // 1. The board, with a place for every string of this piano.
    bdsmtest::MadeLive::Size size = bdsmtest::MadeLive::of_record();
    size.note.clear(), size.unison.clear();
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      for (int i = 0; i < spec->keys[k].key.unison; ++i)
        size.note.push_back(static_cast<std::uint8_t>(bdsm::PianoSpec::kLowestNote + k)),
            size.unison.push_back(static_cast<std::uint8_t>(i));
    const std::vector<std::byte> file = bdsmtest::MadeLive(1, size).table().file();
    bdsm::ModeTable table;
    if (table.open(file) != bdsm::Status::ok) return;
    bdsm::HeapArena of_board(bdsm::LiveBoard::required_bytes(table));
    bdsm::LiveBoard board;
    if (board.init(of_board, table, PianoMessages::kFs) != bdsm::Status::ok) return;
    // 2. The strings' table, and the piano, which keeps nothing of either.
    bdsm::HeapArena of_strings(bdsm::PianoStringTable::required_bytes(*spec));
    bdsm::PianoStringTable strings;
    if (bdsm::make_piano_strings(*spec, of_strings, strings) != bdsm::Status::ok) return;
    const std::size_t bytes = Piano::required_bytes(*spec, strings, board);
    if (bytes == 0) return;
    arena_ = std::make_unique<bdsm::HeapArena>(bytes);
    ready_ = piano_->init(*arena_, *spec, strings, board) == bdsm::Status::ok && piano_->blocks_ready();
  }
  LivePianoLoad(const LivePianoLoad&) = delete;
  LivePianoLoad& operator=(const LivePianoLoad&) = delete;
  ~LivePianoLoad() { unbind(); }

  /// The board, the strings' table and the piano were built.
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// The start of a run: the piano at rest, on the crew's two pools. unbind() before the crew goes.
  [[nodiscard]] bool bind(Crew& crew, const Threads& threads) {
    using Wait = bdsm::pools::TimedSpin;
    unbind();
    piano_->reset();
    piano_->set_board_participants(threads.beside + 1);
    return (threads.strings == 1 || piano_->bind_executor<Wait>(crew.pool()) == bdsm::Status::ok) &&
           (threads.beside == 0 || piano_->bind_board_executor<Wait>(crew.beside()) == bdsm::Status::ok);
  }
  void unbind() { piano_->unbind_executor(), piano_->unbind_board_executor(); }

  /// A host's block of n samples, a multiple of 32, with the play's messages, on the caller's thread; whether
  /// a key was struck goes to `struck`. False where a pool refused a block or a job.
  bool block(Crew& crew, PianoMessages& messages, int n, bool& struck) noexcept {
    if (!crew.begin_beside()) return false;
    struck = false;
    for (int s = 0; s < n; s += bdsm::kControlPeriod) {
      struck = messages.next() || struck;
      piano_->process(messages.messages(), messages.count(), out_[0].data(), out_[1].data(),
                      bdsm::kControlPeriod);
      if (piano_->executor_bound() && piano_->last_job_status() != bdsm::Status::ok) return false;
    }
    return true;
  }

 private:
  using Piano = bdsm::Piano<double, bdsm::LiveBodyAhead>;
  std::unique_ptr<bdsm::HeapArena> arena_;  ///< the piano's memory
  std::unique_ptr<Piano> piano_ = std::make_unique<Piano>();
  std::array<std::array<float, bdsm::kControlPeriod>, 2> out_{};  ///< 32 samples of its two channels
  bool ready_ = false;                                            ///< ready()
};

}  // namespace bdsmbench
