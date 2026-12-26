#pragma once
// -- Bench / bdsm_threads: the live board's passes on a group of threads of their own ----------------------
// OBJECT:    BoardLoad, the live soundboard of ADR-0012 at the real one's size under a grand's strings,
//            stepped as the live piano steps it (LiveBodyAhead): its modes one or two blocks of four samples
//            ahead on a second pool, the samples on the caller; with a stand-in for the strings' own work.
// INVARIANT: the board is the engine's own code, on a made-up table whose sizes are the real one's; the
//            strings' work is a span of time, not a computation, so its length is the run's to choose; what a
//            play's waits and passes took goes into room made off the audio thread.
// ENFORCED:  test: ctest's bdsm_threads_smoke; test_live_pass.cpp (that the threads change no bit); review:
//            report only.
// SEE:       main.cpp ("board"); crew.hpp (the two pools); assemblies/live_ahead.hpp (the board and its
//            threads); bench_live_board.cpp (the same board on one thread); ADR-0012 7 and 9 (the time there
//            is); ADR-0017 3 (strings in blocks of sixteen samples).
//
// A play, for each sixteen samples:
//
//   the caller           the strings' visits, which fall due all at once: `visits_us` for each sample
//                        sixteen samples of the board under strings that pull from a table and answer
//   the board's group    a pass over the modes for each four samples, as far ahead as the board looks
//
// In the live piano four threads share the caller's part, each sample of the board in chunks and with what
// its forces do later beside them (LiveBody, "Who does what"). Here one thread stands for all four: it does
// the parts of a sample one after the other and leaves out what comes later, so that it takes about as long
// as four would together. What it needs to hear from the board's group, and when, is the same.
//
// `alone` runs the passes one after the other with nothing beside them: how long the board's group takes.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_body.hpp"
#include "bdsm/config.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/rt/ahead_job.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "bdsm_threads/crew.hpp"
#include "bdsm_threads/machine.hpp"
#include "made_live_board.hpp"

namespace bdsmbench {

/// The live board and what stands in for the rest of the piano (the overview).
class BoardLoad {
 public:
  static constexpr int kStringsBlock = 16;  ///< samples in a block of the strings'

  /// How a run plays.
  struct Play {
    int beside = 0;          ///< the board's workers
    double visits_us = 0.0;  ///< the strings' visits, for each sample
    bool alone = false;      ///< only passes, one after the other
    [[nodiscard]] auto operator<=>(const Play&) const = default;
  };
  /// What a run's passes took, in microseconds, and who did them.
  struct Times {
    std::vector<double> pass_us;  ///< alone: from a pass's opening to its end
    std::vector<double> edge_us;  ///< else the caller's time at a block's start, its wait for the pass inside
    std::int64_t units = 0;       ///< of the passes
    std::int64_t left = 0;        ///< of them, those that the caller had to do
    /// Room for n blocks of four samples.
    void reserve(std::size_t n) { pass_us.reserve(n), edge_us.reserve(n); }
  };

  /// The board with its passes `ahead` blocks ahead, 1 or 2.
  explicit BoardLoad(int ahead)
      : file_(bdsmtest::MadeLive(1, bdsmtest::MadeLive::of_record()).table().file()) {
    if (table_.open(file_) != bdsm::Status::ok) return;
    of_board_ = std::make_unique<bdsm::HeapArena>(bdsm::LiveBoard::required_bytes(table_));
    if (board_.init(*of_board_, table_, 48000.0) != bdsm::Status::ok) return;
    of_body_ = std::make_unique<bdsm::HeapArena>(bdsm::LiveBodyAhead::required_bytes(board_, ahead, kMost));
    if (body_.init(*of_body_, board_, ahead, kMost) != bdsm::Status::ok) return;
    const std::vector<double> z(static_cast<std::size_t>(body_.rows()), 5.0);  // [N s/m]
    ready_ = body_.take_strings(z.data()) == bdsm::Status::ok;
    for (int t = 0; t < kPulls; ++t)
      for (int i = 0; i < body_.rows(); ++i)
        table_of_pulls_.push_back(std::sin(6.2831853 * (55.0 + 37.0 * i) * t / 48000.0));
    pull_.assign(static_cast<std::size_t>(body_.seats()), 0.0);
  }

  /// The board and its job were built.
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// Its passes on the crew's second pool, for a play. Off the audio thread; unbind() before the crew goes.
  [[nodiscard]] bool bind(Crew& crew, const Play& play) {
    unbind();
    return play.beside == 0 || body_.bind<bdsm::pools::TimedSpin>(crew.beside()) == bdsm::Status::ok;
  }
  void unbind() { body_.unbind(); }

  /// A host's block of n samples as `play` says, on the caller's thread; into `times` where `logged`. False
  /// where the second pool refused its block.
  bool block(Crew& crew, const Play& play, int n, bool logged, Times& times) noexcept BDSM_NONBLOCKING {
    if (!crew.begin_beside()) return false;
    body_.begin_buffer(play.beside + 1);
    for (int s = 0; s < n; ++s) {
      if (s % kStringsBlock == 0) visit(play.visits_us * kStringsBlock);
      if (s % kB == 0) {
        const std::uint64_t t0 = watch_.now();
        body_.begin();
        const int left = body_.job().left_to_caller();
        if (play.alone && play.beside > 0)
          while (!body_.job().done()) bdsm::rt::cpu_relax();
        if (logged) {
          const double us = watch_.us(t0, watch_.now());
          keep(play.alone ? times.pass_us : times.edge_us, us);
          times.units += body_.pass_units(), times.left += left;
        }
      }
      if (!play.alone) sample();
    }
    return true;
  }

 private:
  static constexpr int kB = bdsm::LiveBody::kSamples;
  static constexpr int kMost = 8;    ///< participants of the job, at most
  static constexpr int kPulls = 64;  ///< samples of the strings' pulls in the table

  BDSM_POOLS_ESCAPE_BEGIN
  /// A push_back into reserved room.
  static void keep(std::vector<double>& to, double x) noexcept BDSM_NONBLOCKING {
    if (to.size() < to.capacity()) to.push_back(x);
  }
  BDSM_POOLS_ESCAPE_END

  /// A sample in its parts, without what its forces do later (the overview). The strings pull as the table
  /// says, and a little as their ends move.
  void sample() noexcept BDSM_NONBLOCKING {
    const auto ends = static_cast<std::size_t>(body_.rows());
    const double* const f = &table_of_pulls_[sample_ * ends];
    for (std::size_t i = 0; i < ends; ++i)
      pull_[static_cast<std::size_t>(body_.seat_of(static_cast<int>(i)))] =
          f[i] + 0.5 * body_.flow(static_cast<int>(i));
    sample_ = (sample_ + 1) % kPulls;
    for (int c = 0; c < body_.chunks(); ++c) body_.gather(c, pull_.data());
    body_.solve();
    body_.offer();
    for (int c = 0; c < body_.chunks(); ++c) body_.spread(c);
    body_.heard();
  }
  /// The strings' visits: multiply-adds on numbers of its own until the time is over.
  void visit(double us) noexcept BDSM_NONBLOCKING {
    for (const std::uint64_t t0 = watch_.now(); watch_.us(t0, watch_.now()) < us;)
      for (int k = 0; k < 4; ++k)
        for (double& x : numbers_) x = 0.5 * x + 1e-3;
  }

  const Stopwatch& watch_ = stopwatch();
  std::vector<std::byte> file_;
  bdsm::ModeTable table_;
  std::unique_ptr<bdsm::HeapArena> of_board_, of_body_;
  bdsm::LiveBoard board_;
  std::vector<double> table_of_pulls_, pull_;
  std::size_t sample_ = 0;    ///< of the pulls' table
  double numbers_[256] = {};  ///< visit()'s
  bool ready_ = false;
  bdsm::LiveBodyAhead body_;  ///< last: its end waits for the workers
};

}  // namespace bdsmbench
