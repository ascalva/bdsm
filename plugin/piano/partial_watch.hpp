#pragma once
// -- Plugin / PartialWatch: how much each partial sounds, from the audio thread to the window ---------------
// OBJECT:    PartialWatch, a table with the energy of every partial of every key. The audio thread fills it,
//            a few keys after each block, for as long as a window looks at it.
// INVARIANT: neither thread waits for the other or allocates; every look buys one round over all keys, and
//            while nobody looks the audio thread reads nothing; a round is spread over a fifteenth of a
//            second of the sound's own time, however long the blocks are; when no block has come for half a
//            second the table is dark.
// ENFORCED:  test: test_plugin_strings.cpp ("... the watch over the partials", "... they light up");
//            test_plugin_realtime.cpp (T5: no allocation and no system call while a window looks).
// SEE:       bdsm/engine/grand_piano.hpp (partial_energies(), who is asked); key_tables.hpp (the tables, and
//            how bright what is); piano_editor.hpp (who looks).
//
// The keys take turns. To ask the piano for every partial of every key after one block would make that block
// late, and the others not:
//
//   the window's look    takes the table as it is, and asks for a new round
//   after each block     88 x 15 x the block's length [s] keys are read, the next ones in turn; a new round
//                        begins only if it has been asked for since the last one began
//
// So what a picture shows is a fifteenth of a second old at most, and its keys are not all of the same
// moment. The eye sees neither.
//
// What it costs. A string that rings freely is read in no time. One that lies under its damper is kept by
// other numbers than its partials' (own_partials.hpp), and to work these out takes the square of how many
// there are: nothing in the treble, a tenth of a millisecond for a key of the bass. A round while eight keys
// sound took 0.9 ms (M2 Pro, 2026-12-27), so fifteen of them are 1.3 % of a second. The turns don't go up the
// keyboard one by one but by 37 keys at a time, so that the bass is spread evenly over the round.
//
// Each energy is an atomic number by itself, written by one thread and read by the other, in no order that
// counts.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <span>

#include "key_tables.hpp"

namespace bdsm::plugin::piano {

/// The table between the two threads (the overview).
class PartialWatch {
 public:
  static constexpr double kRoundsPerS = 15.0;  ///< so often it goes over all keys while somebody looks [Hz]
  static constexpr int kStep = 37;             ///< from one key to the next in turn: it divides nothing of 88
  static constexpr int kPatience = 15;         ///< so many looks may go unanswered before the table is dark

  /// The table as it is now, and the order for a new round. For one thread, the message thread.
  void look(PartialTable& to) noexcept {
    unanswered_ = asked_.exchange(true, std::memory_order_relaxed) ? unanswered_ + 1 : 0;
    const bool dark = unanswered_ > kPatience;
    for (std::size_t k = 0; k < to.size(); ++k)
      std::transform(energy_[k].begin(), energy_[k].end(), to[k].begin(),
                     [dark](const auto& e) { return dark ? 0.0F : e.load(std::memory_order_relaxed); });
  }

  /// The audio thread has played `samples` at `rate_hz`. The keys whose turn it is are read by
  /// `read(key, to)`, which fills all of `to` as GrandPiano::partial_energies() does.
  template <class Read>
  void after_block(int samples, double rate_hz, Read&& read) noexcept {
    for (due_ += kKeys * kRoundsPerS * samples / rate_hz; due_ >= 1.0; due_ -= 1.0) {
      if (next_ == 0) {
        if (!asked_.load(std::memory_order_relaxed)) {
          due_ = 0.0;  // nobody looks, so nothing is owed later either
          return;
        }
        asked_.store(false, std::memory_order_relaxed);
      }
      std::array<double, kPartials> held{};
      read(next_, std::span<double>(held));
      std::array<std::atomic<float>, kPartials>& to = energy_[static_cast<std::size_t>(next_)];
      for (std::size_t n = 0; n < held.size(); ++n)
        to[n].store(static_cast<float>(held[n]), std::memory_order_relaxed);
      next_ = (next_ + kStep) % kKeys;  // it comes back to 0 when it has been everywhere
    }
  }

  /// All dark, as at the start. While no block is being played.
  void clear() noexcept {
    for (auto& key : energy_)
      for (std::atomic<float>& e : key) e.store(0.0F, std::memory_order_relaxed);
    due_ = 0.0, next_ = 0;
  }

 private:
  std::array<std::array<std::atomic<float>, kPartials>, kKeys> energy_{};  ///< the table [J]
  std::atomic<bool> asked_{false};  ///< there has been a look since the last round began
  int unanswered_ = 0;              ///< looks in a row that found the one before not answered yet
  double due_ = 0.0;                ///< how many keys the audio thread is behind
  int next_ = 0;                    ///< the next one that it reads
};

}  // namespace bdsm::plugin::piano
