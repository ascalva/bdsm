#pragma once
// -- Tests / InBlocks: a piano whose strings go in blocks, as a candidate for the accuracy gate -------------
// OBJECT:    PianoInBlocks, a Candidate (gate.hpp): a piano of the engine whose strings and bridge go 16
//            samples at a time (junctions/cluster_blocks.hpp), and the way to the blocks of such a piano;
//            InBlocks, the same on the spec's own board.
// INVARIANT: it starts from the judged engine's own state, to the bit but for the partials' frame, and goes
//            on without looking at that engine again; the events of a run reach it as MIDI, so what the piano
//            itself does at a control tick is judged with the blocks; and so is the way out, because its
//            state is read from its cluster at the end.
// ENFORCED:  test: test_cluster_blocks.cpp; test_piano_live.cpp (on a live board).
// SEE:       gate.hpp (what a candidate is asked for); cluster_blocks.hpp (enter, run, leave); piano.hpp, "In
//            blocks".
//
#include <algorithm>
#include <utility>
#include <vector>

#include "bdsm/assemblies/board_blocks.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/junctions/cluster_blocks.hpp"

#include "exact/dd.hpp"
#include "exact/exact_step.hpp"
#include "exact/gate.hpp"

namespace bdsmtest::exact {

/// The piano's strings in blocks, as piano.hpp has them.
using PianoBlocks = bdsm::ClusterBlocks<double, bdsm::BoardBlocks<4>, 16>;

/// A player's piano, to call what the player does not.
[[nodiscard]] inline bdsm::Piano<double>& piano_in(Player& player) { return player.piano(); }
/// A player's blocks, to work them by hand.
template <class P>
[[nodiscard]] auto& blocks_of(PlayerOf<P>& player) {
  return player.piano().*reveal(typename BlocksOf<P>::Tag{});
}
/// A piano's description with its strings in blocks, as the default has them.
[[nodiscard]] inline bdsm::PianoSpec with_blocks(bdsm::PianoSpec spec) {
  spec.blocks = true;
  return spec;
}

/// The engine's motion carried on by a piano in blocks, of type P (the file's overview).
template <class P>
class PianoInBlocks : public Candidate {
 public:
  /// `stay`: after so many samples the motion goes back into the cluster, wherever in a block that is. The
  /// piano then takes it into blocks again at its next control tick. 0: it stays.
  explicit PianoInBlocks(PlayerOf<P> player, int stay = 0) : player_(std::move(player)), stay_(stay) {}

  /// It plays along, so that its keys, pedals and dampers are where the engine's are.
  void lead(const std::vector<Event>& events, int n) override { player_.play(events, n); }
  /// Its own motion gives way to the engine's.
  [[nodiscard]] bool begin(const bdsm::Piano<double>& engine, const std::vector<FeltId>& resting) override {
    if (!player_.ready() || !blocks_of(player_).ready()) return false;
    felts_ = take_over<dd>(engine, Order::as_listed, resting).felts();
    stayed_ = 0;
    return blocks_of(player_).enter(engine.cluster());
  }
  [[nodiscard]] Motion go(const Inputs& inputs, int n) override {
    Motion out;
    for (int from = 0; from < n;) {
      if (stay_ > 0 && stayed_ == stay_) player_.piano().leave_blocks(), stayed_ = 0;
      const int count = stay_ > 0 ? std::min(stay_ - stayed_, n - from) : n - from;
      Inputs mine;
      for (Event e : inputs.events)
        if (e.at >= from && e.at < from + count) {
          e.at -= from;
          mine.events.push_back(e);
        }
      Motion part = player_.record(mine, count, felts_);
      for (const auto& [all, some] : {std::pair{&out.bridge, &part.bridge},
                                      std::pair{&out.force, &part.force}, std::pair{&out.sound, &part.sound}})
        all->insert(all->end(), some->begin(), some->end());
      from += count, stayed_ += count;
    }
    return out;
  }
  [[nodiscard]] CoupledStep<dd>::State end(const CoupledStep<dd>& truth) override {
    player_.piano().leave_blocks();
    return truth.state_of(player_.cluster());
  }
  [[nodiscard]] std::uint64_t misses() const override { return player_.misses(); }
  /// Its piano, for a test that has something to set in it, or to ask it.
  [[nodiscard]] bdsm::Piano<double>& piano() { return piano_in(player_); }
  /// ... and that one's blocks.
  [[nodiscard]] PianoBlocks& blocks() { return blocks_of(player_); }

 private:
  PlayerOf<P> player_;
  int stay_ = 0;
  int stayed_ = 0;             ///< samples since the motion last went back, or since the run began
  std::vector<FeltId> felts_;  ///< whose forces are recorded
};
/// The same on the spec's own board.
class InBlocks final : public PianoInBlocks<bdsm::Piano<double>> {
 public:
  explicit InBlocks(const bdsm::PianoSpec& spec, int stay = 0)
      : PianoInBlocks(Player(with_blocks(spec)), stay) {}
};

}  // namespace bdsmtest::exact
