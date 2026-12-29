#pragma once
// -- Engine / MicDelays: how much later than its filter each microphone is heard ----------------------------
// OBJECT:    MicDelays, the rule by which the travel times of the microphones count (mic_rig.hpp's
//            MicTravel), and what it needs to know of each: whether it is on, the player's trim, whether it
//            has a table yet, and the way that this table came with.
// INVARIANT: a plain value; what it says depends on its own fields and on nothing else, so two threads that
//            have the same value delay by the same bits.
// ENFORCED:  test: test_grand_microphones.cpp ("how the travel times count"), test_full_grand.cpp ("the ears'
//            half and the desk's half agree").
// SEE:       grand_microphones.hpp (what a way is, and why a player may want it to count otherwise);
//            mics_in_loop.hpp (the second one that goes by this rule); mic_filters.hpp (set_offset: who
//            delays the sound).
//
// Why it is a thing of its own. The filters delay the sound of the soundboard, the desk that of the case, and
// the two must agree, or a hammer's blow and the knock behind it would drift apart when a player moves a
// microphone. On the small live board one thread does both. On the full one the filters are told by whatever
// thread begins the piano's next block, and the desk by the audio thread. So each of them has such a value,
// filled from the same sources, and asks it.
//
// With w_m the way of microphone m and t_m its trim, all in samples, the filters are to add to w_m
//
//   nearest first   t_m - min w     the least way of all that are on and have a table
//   real            t_m
//   aligned         t_m - w_m

#include <array>
#include <cmath>
#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/engine/mic_rig.hpp"

namespace bdsm::engine {

/// What decides when each microphone is heard (the overview). One thread at a time.
struct MicDelays {
  static constexpr std::size_t kMics = MicRig::kMics;  ///< microphones

  MicTravel travel = MicTravel::nearest_first;  ///< the player's choice for all of them
  std::array<bool, kMics> on{};                 ///< the microphone is on, and its sound goes somewhere
  std::array<double, kMics> trim{};             ///< the player's own delay, or the opposite [samples]
  std::array<bool, kMics> has{};                ///< it has a table
  std::array<double, kMics> way{};              ///< how late that table's sound arrives [samples]

  /// What the filter of each microphone has to add to its way [samples]. The filters hold the sum to what
  /// they can do (MicFilters::set_offset).
  [[nodiscard]] std::array<double, kMics> offsets() const noexcept BDSM_NONBLOCKING {
    double nearest = 0.0;
    bool any = false;
    for (std::size_t m = 0; m < kMics; ++m) {
      if (!on[m] || !has[m]) continue;
      nearest = any ? std::fmin(nearest, way[m]) : way[m];
      any = true;
    }
    std::array<double, kMics> offset = trim;
    for (std::size_t m = 0; m < kMics; ++m) {
      if (travel == MicTravel::nearest_first) offset[m] -= nearest;
      if (travel == MicTravel::aligned) offset[m] -= way[m];
    }
    return offset;
  }
};

}  // namespace bdsm::engine
