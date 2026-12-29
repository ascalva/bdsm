#pragma once
// -- Tests / another tuning while a piano plays: a front end's side of it, and what has to come out ---------
// OBJECT:    a change of tuning made between two blocks of a score, as a front end's thread makes it beside
//            the audio thread (play_change), and when each part of it began (Played); what the new piano
//            hears of the score (heard_by_the_new); a tuning far enough from the tables' to be heard as
//            another one (meantone).
// INVARIANT: when the change falls follows from the blocks and from ChangeOver's fade alone, by the rules of
//            change_over.hpp written down here a second time.
// ENFORCED:  by the cases that use it.
// SEE:       change_over.hpp, grand_piano.hpp ("Another piano while it plays"); engine_fixture.hpp (scores);
//            test_grand_change.cpp and test_grand_microphones.cpp (the users).

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/tuning.hpp"
#include "bdsm/engine/grand_piano.hpp"

#include "engine_fixture.hpp"

namespace bdsmtest::grand_change {

using bdsm::PianoTuning;
using bdsm::engine::GrandPiano;
using bdsmtest::engine::Stereo;
using bdsmtest::engine::Timed;

/// Quarter-comma meantone on C at so many hertz, without a stretch.
inline PianoTuning meantone(double a4_hz) {
  bdsm::ReferenceTuning reference;
  reference.temperament = bdsm::Temperament::quarter_comma_meantone;
  reference.a4_hz = a4_hz;
  PianoTuning tuning;
  REQUIRE(bdsm::key_pitches(reference, tuning.pitches) == bdsm::Status::ok);
  tuning.stretch = 0.0;
  return tuning;
}

/// The first control tick at or after sample t.
constexpr std::uint64_t tick_at(std::uint64_t t) {
  constexpr auto period = static_cast<std::uint64_t>(bdsm::kControlPeriod);
  return (t + period - 1) / period * period;
}
/// The fade, 30 ms, in whole ticks at 48 kHz.
inline constexpr std::uint64_t kFade = 1440;

/// How many samples the piano that plays has rendered.
inline std::uint64_t clock_of(const GrandPiano& grand) {
  if (grand.on_full_board()) return static_cast<std::uint64_t>(grand.full_piano()->sample_time());
  return static_cast<std::uint64_t>(grand.on_live_board() ? grand.live_piano()->sample_time()
                                                          : grand.piano()->sample_time());
}

/// A render with a change in it.
struct Played {
  Stereo out;                ///< its samples
  std::uint64_t asked = 0;   ///< the first one of the block before which the change was asked for
  std::uint64_t fades = 0;   ///< the first one of the fade
  std::uint64_t silent = 0;  ///< the first one without a piano
  std::uint64_t taken = 0;   ///< the new piano's first
};

/// `score` over `side` through a prepared instrument, in blocks as `next_block()` gives them. Before the
/// first block at or after `ask_at` the front end asks for another tuning (null: the tables'), and right
/// after the block in which the audio thread has left the old piano it makes the change.
template <class NextBlock>
Played play_change(GrandPiano& grand, const std::vector<Timed>& score, const Stereo& side,
                   const PianoTuning* to, std::uint64_t ask_at, NextBlock&& next_block) {
  GrandPiano::Made made;
  REQUIRE(GrandPiano::make(grand.order(to), made) == bdsm::Status::ok);
  Played p;
  std::uint64_t t = 0;
  bool asked = false, changed = false;
  p.out = bdsmtest::engine::play(
      grand, score, side, next_block,
      [&](int /*n*/) {
        if (asked || t < ask_at) return;
        REQUIRE(grand.ask_for(made) == bdsm::Status::ok);
        asked = true;
        p.asked = t, p.fades = tick_at(t);
      },
      [&](int n) {
        t += static_cast<std::uint64_t>(n);
        if (!grand.has_left()) return;
        REQUIRE(grand.change(made) == bdsm::Status::ok);
        made.drop();
        changed = true;
      });
  REQUIRE(changed);
  p.silent = p.fades + kFade;
  p.taken = t - clock_of(grand);
  return p;
}

/// The first event of `score` at or after sample t.
inline std::size_t first_at(const std::vector<Timed>& score, std::uint64_t t) {
  const auto e = std::find_if(score.begin(), score.end(), [t](const Timed& x) { return x.t >= t; });
  return static_cast<std::size_t>(e - score.begin());
}

/// The score of a piano that takes the old one's place at `taken`, after the old one has heard the messages
/// before the event `waiting` and no other: each parameter at its last value, the pedals as they stood, the
/// sostenuto's first, and the messages that have waited, all at its first sample; then the rest, each at its
/// own.
inline std::vector<Timed> heard_by_the_new(const std::vector<Timed>& score, std::size_t waiting,
                                           std::uint64_t taken) {
  std::map<int, float> parameter;
  std::map<int, int> pedal;
  for (std::size_t i = 0; i < score.size(); ++i) {
    const Timed& e = score[i];
    if (e.param >= 0 && e.t <= taken) parameter[e.param] = e.value;
    if (e.param < 0 && i < waiting && (e.b[0] & 0xF0) == 0xB0) pedal[e.b[1]] = e.b[2];
  }
  std::vector<Timed> heard;
  for (const auto& [index, value] : parameter) heard.push_back(bdsmtest::engine::set(0, index, value));
  for (const int number : {66, 64, 67})
    if (pedal.contains(number) && pedal[number] > 0)
      heard.push_back(bdsmtest::engine::cc(0, number, pedal[number]));
  for (std::size_t i = 0; i < score.size(); ++i) {
    const Timed& e = score[i];
    if (e.param >= 0 ? e.t <= taken : i < waiting) continue;
    heard.push_back(e);
    heard.back().t = e.t > taken ? e.t - taken : 0;
  }
  return heard;
}

/// Samples [from, to) of both channels.
inline Stereo part(const Stereo& x, std::uint64_t from, std::uint64_t to) {
  const auto cut = [&](const std::vector<float>& c) {
    return std::vector<float>(c.begin() + static_cast<std::ptrdiff_t>(from),
                              c.begin() + static_cast<std::ptrdiff_t>(to));
  };
  return {cut(x.l), cut(x.r)};
}

}  // namespace bdsmtest::grand_change
