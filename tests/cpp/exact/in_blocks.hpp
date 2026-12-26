#pragma once
// -- Tests / Strings in blocks, as a candidate for the accuracy gate ----------------------------------------
// OBJECT:    InBlocks, a Candidate (gate.hpp) whose strings and bridge go 16 samples at a time
//            (junctions/cluster_blocks.hpp), and the way to the blocks of a piano of the engine.
// INVARIANT: it starts from the engine's own state, to the bit but for the partials' frame, and goes on
//            without looking at the engine again; it hands its state to a cluster of its own at the end, so
//            that the way out is judged as well as the blocks.
// ENFORCED:  test: test_cluster_blocks.cpp.
// SEE:       gate.hpp (what a candidate is asked for); cluster_blocks.hpp (enter, run, leave).
//
// Only calm scenes so far: nothing strikes a string in a run and no damper moves. (What moves comes with
// ADR-0017's steps 6a and 6b.)

#include <cstddef>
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

struct PianoBlocksMember {
  friend constexpr auto reveal(PianoBlocksMember) noexcept;
};
struct PlayerPiano {
  friend constexpr auto reveal(PlayerPiano) noexcept;
};
template struct Reveal<PianoBlocksMember, &bdsm::Piano<double>::blocks_>;
template struct Reveal<PlayerPiano, &Player::piano_>;

/// The blocks of a player's piano, to work them by hand.
[[nodiscard]] inline PianoBlocks& blocks_of(Player& player) {
  return (*(player.*reveal(PlayerPiano{}))).*reveal(PianoBlocksMember{});
}
/// A piano's description with its strings in blocks.
[[nodiscard]] inline bdsm::PianoSpec with_blocks(bdsm::PianoSpec spec) {
  spec.blocks = true;
  return spec;
}

/// The engine's motion carried on in blocks (the file's overview).
class InBlocks final : public Candidate {
 public:
  /// Its own piano of `spec` gives it the tables. `stay`: after so many samples, a multiple of 16, the motion
  /// goes back into the cluster and comes in again; 0: it stays for the whole run.
  explicit InBlocks(const bdsm::PianoSpec& spec, int stay = 0) : player_(with_blocks(spec)), stay_(stay) {}

  /// Its own piano plays along, so that its dampers are where the engine's are.
  void lead(const std::vector<Event>& events, int n) override { player_.play(events, n); }
  [[nodiscard]] bool begin(const bdsm::Piano<double>& engine) override {
    if (!player_.ready() || !blocks_of(player_).ready()) return false;
    strengths_ = CoupledStep<dd>::damper_strengths(engine.cluster());
    felts_ = take_over<dd>(engine).felts().size();
    done_ = 0;
    return blocks_of(player_).enter(engine.cluster());
  }
  /// n samples, a multiple of 16. Of a scene that is not calm: nothing, which the gate reports.
  [[nodiscard]] Motion go(const Inputs& inputs, int n) override {
    Motion out;
    bool calm = inputs.events.empty() && n % PianoBlocks::kBlock == 0;
    for (const Inputs::Dampers& d : inputs.dampers) calm = calm && d.strength == strengths_;
    if (!calm) return out;
    PianoBlocks& b = blocks_of(player_);
    for (int i = 0; i < n; i += PianoBlocks::kBlock, done_ += PianoBlocks::kBlock) {
      if (stay_ > 0 && done_ > 0 && done_ % stay_ == 0) {
        b.leave();
        if (!b.enter()) return Motion{};
      }
      b.run([&](int) noexcept {
        for (int r = 0; r < b.rows(); ++r) out.bridge.emplace_back(b.row_speed(r));
        for (std::size_t f = 0; f < felts_; ++f) out.force.emplace_back(0.0);
        for (int j = 0; j < Player::kMics; ++j) out.sound.emplace_back(b.body().pressure(j));
      });
    }
    return out;
  }
  [[nodiscard]] CoupledStep<dd>::State end(const CoupledStep<dd>& truth) override {
    blocks_of(player_).leave();
    return truth.state_of(player_.cluster());
  }

 private:
  Player player_;
  int stay_ = 0;
  int done_ = 0;                   ///< samples of the run so far
  std::size_t felts_ = 0;          ///< whose forces are recorded: zeros
  std::vector<double> strengths_;  ///< the dampers at the run's start
};

}  // namespace bdsmtest::exact
