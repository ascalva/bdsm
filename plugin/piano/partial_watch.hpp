#pragma once
// -- Plugin / PartialWatch: how much each partial sounds, from the audio thread to the window ---------------
// OBJECT:    PartialWatch, a table with the energy of every partial of every key. The audio thread fills it,
//            a few keys after each block, for as long as a window looks at it.
// INVARIANT: neither thread waits for the other or allocates; every look buys one round over all keys, and
//            while nobody looks the audio thread reads nothing; a round is spread over a fifteenth of a
//            second of the sound's own time, however long the blocks are, or over more; a key is read only
//            while a quarter of the block's time is left, and a second one in the same block only while
//            reading has taken less than 3 % of it; when nothing has been read for half a second the table
//            is dark.
// ENFORCED:  test: test_plugin_strings.cpp ("... the watch over the partials", "... they light up");
//            test_plugin_realtime.cpp (T5: no allocation and no system call while a window looks).
// SEE:       bdsm/engine/grand_piano.hpp (partial_energies(), who is asked); worker_pool.hpp (used(), the
//            block's clock); key_tables.hpp (the tables, and how bright what is); piano_editor.hpp (who
//            looks).
//
// The keys take turns. To ask the piano for every partial of every key after one block would make that block
// late, and the others not:
//
//   the window's look    takes the table as it is, and asks for a new round
//   after each block     88 x 15 x the block's length [s] keys are read, the next ones in turn, as far as the
//                        block has time for them; a new round begins only if it has been asked for since the
//                        last one began
//
// So what a picture shows is as a rule a fifteenth of a second old at most, and its keys are not all of the
// same moment. The eye sees neither.
//
// On the full soundboard other threads are still at work on the last 32 samples when a block returns
// (full_grand.hpp), and nobody can look at a string then. So before the first key after a block the piano is
// asked to come to an end with them (`ready`), and the audio thread helps. That is the piano's own work, a
// little earlier than it would have been done.
//
// What it costs. A string that rings freely is read in no time. One that lies under its damper is kept by
// other numbers than its partials' (own_partials.hpp), and to work these out takes a table of the square of
// how many there are, too large for the processor's nearest memory. The dearest keys, those in the middle of
// the bass, cost 0.05 to 0.08 ms each (M2 Pro, 2026-12-27). After a block of 128 samples, which plays 2.7 ms,
// reading took 0.01 ms on average in a dense piece and 0.03 ms in one with many dampers down, but after one
// block in a hundred 0.2 ms. The turns don't go up the keyboard one by one but by 37 keys at a time, so that
// the bass is spread evenly over the round.
//
// No block is late for it. A picture must not cost the sound anything, and there are blocks that need most of
// their time for themselves. So the watch goes by the block's own clock, before each key:
//
//   a quarter of the block's time or less is left       no key is read, and the piano is not asked either
//   reading has taken 3 % of the block's time so far    no other one is
//
// What is not read then waits for the next blocks, one round of it at most. The first rule keeps the piano in
// time. The second is for the other tracks of a project, which may need the time that the piano leaves. A
// computer that is busy all the time therefore shows a picture that is older, and in the end a dark one.
// Where nobody waits for a block, in a render, the clock stands still, and every key gets its turn.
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
  static constexpr double kUntil = 0.75;       ///< no key is read when so much of the block's time is gone
  static constexpr double kShare = 0.03;       ///< nor another one when reading has taken so much of it

  /// The table as it is now, and the order for a new round. For one thread, the message thread.
  void look(PartialTable& to) noexcept {
    asked_.store(true, std::memory_order_relaxed);
    const unsigned read = read_.load(std::memory_order_relaxed);
    unanswered_ = read == seen_ ? unanswered_ + 1 : 0;
    seen_ = read;
    const bool dark = unanswered_ > kPatience;
    for (std::size_t k = 0; k < to.size(); ++k)
      std::transform(energy_[k].begin(), energy_[k].end(), to[k].begin(),
                     [dark](const auto& e) { return dark ? 0.0F : e.load(std::memory_order_relaxed); });
  }

  /// The audio thread has played `samples` at `rate_hz`; without a rate (0) there is no turn to take. The
  /// keys whose turn it is are read by `read(key, to)`, which fills all of `to` as
  /// GrandPiano::partial_energies() does; before the first of them comes `ready()`, after which they can be.
  /// `used()` is the block's clock: how much of its time is gone, 1 when it is due (WorkerPool::used()).
  template <class Used, class Ready, class Read>
  void after_block(int samples, double rate_hz, Used&& used, Ready&& ready, Read&& read) noexcept {
    if (!(rate_hz > 0.0)) return;
    due_ = std::min(due_ + kKeys * kRoundsPerS * samples / rate_hz, static_cast<double>(kKeys));
    if (due_ < 1.0 || nobody_looks() || used() >= kUntil) return;  // what is due stays due
    ready();
    for (const double until = std::min(kUntil, used() + kShare); due_ >= 1.0; due_ -= 1.0) {
      if (nobody_looks() || used() >= until) return;
      if (next_ == 0) asked_.store(false, std::memory_order_relaxed);
      std::array<double, kPartials> held{};
      read(next_, std::span<double>(held));
      std::array<std::atomic<float>, kPartials>& to = energy_[static_cast<std::size_t>(next_)];
      for (std::size_t n = 0; n < held.size(); ++n)
        to[n].store(static_cast<float>(held[n]), std::memory_order_relaxed);
      read_.store(read_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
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
  /// A round is over and no other one has been asked for: then nothing is owed later either.
  bool nobody_looks() noexcept {
    if (next_ != 0 || asked_.load(std::memory_order_relaxed)) return false;
    due_ = 0.0;
    return true;
  }

  std::array<std::array<std::atomic<float>, kPartials>, kKeys> energy_{};  ///< the table [J]
  std::atomic<bool> asked_{false};  ///< there has been a look since the last round began
  std::atomic<unsigned> read_{0};   ///< how many keys the audio thread has read, round and round
  unsigned seen_ = 0;               ///< read_ at the last look
  int unanswered_ = 0;              ///< looks in a row since which no key had been read
  double due_ = 0.0;                ///< how many keys the audio thread is behind
  int next_ = 0;                    ///< the next one that it reads
};

}  // namespace bdsm::plugin::piano
