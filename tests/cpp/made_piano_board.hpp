#pragma once
// -- Tests / made piano board: a full board for the whole piano that nobody has computed -------------------
// OBJECT:    a board given by its modes (made_table.hpp's Known) with a place for every string of the default
//            piano: some_piano_board().
// INVARIANT: the places are the default piano's strings, key by key from the lowest, as the generator writes
//            them (tools/bdsmtools/fem/board_table.py); the same call gives the same board.
// ENFORCED:  test: test_piano_full_board.cpp (every string finds its place).
// SEE:       made_table.hpp (the table made from it); bdsm/assemblies/full_board.hpp (what reads the table).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include "bdsm/assemblies/piano_spec.hpp"

#include "made_table.hpp"
#include "test_util.hpp"

namespace bdsmtest {

/// Gives `b` a place for every string of the default piano, key by key.
inline void every_string(Known& b) {
  const bdsm::PianoSpec s = bdsm::default_piano_spec(48000.0);
  b.note.clear();
  b.unison.clear();
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
    for (int i = 0; i < s.keys[k].key.unison; ++i) {
      b.note.push_back(static_cast<std::uint8_t>(bdsm::PianoSpec::kLowestNote + k));
      b.unison.push_back(static_cast<std::uint8_t>(i));
    }
}

/// A made-up board for the whole piano: `modes` modes at random from 50 Hz to 20 kHz, weights of a real
/// board's size, two microphones.
inline Known some_piano_board(int modes) {
  std::mt19937_64 rng(4);
  std::uniform_real_distribution<double> at(50.0, 20000.0);
  std::normal_distribution<double> w;
  Known b;
  every_string(b);
  for (int n = 0; n < modes; ++n) b.freq_hz.push_back(at(rng));
  std::sort(b.freq_hz.begin(), b.freq_hz.end());
  for (const double f : b.freq_hz) {
    b.decay_per_s.push_back(0.02 * kPi * f);
    b.mass_kg.push_back(1.0);
  }
  const auto fill = [&](std::vector<std::vector<double>>& x, std::size_t rows, double size) {
    x.assign(rows, {});
    for (std::vector<double>& r : x)
      for (int n = 0; n < modes; ++n) r.push_back(size * w(rng));
  };
  fill(b.weight, b.ports(), 0.3);
  fill(b.mic_accel, 2, 0.01);
  fill(b.mic_vel, 2, 0.1);
  return b;
}

}  // namespace bdsmtest
