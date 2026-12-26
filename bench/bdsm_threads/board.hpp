#pragma once
// -- Bench / bdsm_threads: the live board between two groups of threads -------------------------------------
// OBJECT:    BoardLoad, the live soundboard of ADR-0012 at the real one's size, stepped as the live piano
//            steps it: its modes a block of four samples ahead on a second pool (LivePass), what the last
//            pushes do later on the strings' pool (LiveSums), the samples on the caller; with a stand-in for
//            the strings' own work and for the solution of a sample.
// INVARIANT: the passes, the sums and the samples are the engine's own code, on a made-up board whose sizes
//            are the real one's; the strings' work is a span of time that the group shares, not a
//            computation, so its length is the run's to choose; what a play's waits and passes took goes
//            into room made off the audio thread.
// ENFORCED:  test: ctest's bdsm_threads_smoke; test_live_pass.cpp (that the threads change no bit); review:
//            report only.
// SEE:       main.cpp ("board"); crew.hpp (the two pools); assemblies/live_pass.hpp (the two jobs);
//            bench_live_board.cpp (the same board on one thread); ADR-0012 7 and 9 (the time there is);
//            ADR-0017 3 (strings in blocks of sixteen samples, and what their threads do in between).
//
// A play, for each sixteen samples:
//
//   the strings' group   the strings' own work, shared: `pad_us` of one core for each sample
//   the caller           sixteen samples: the row's free moves, a solve, the push
//   the strings' others  what each pair of pushes does later, as pieces
//   the board's group    a pass over the modes for each four samples, a block ahead
//
// The solve is one product with a symmetric matrix of the rows' size, which is what the piano's will mostly
// be. `alone` runs the passes one after the other with nothing beside them: how long the board's group takes.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_pass.hpp"
#include "bdsm/config.hpp"
#include "bdsm/la/symmetric_strips.hpp"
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
  static constexpr int kPads = 16;          ///< pieces that their work comes in

  /// How a run plays.
  struct Play {
    int strings = 1;      ///< the caller and the strings' workers
    int beside = 0;       ///< the board's workers
    double pad_us = 0.0;  ///< the strings' own work, one core's, for each sample
    bool alone = false;   ///< only passes, one after the other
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

  BoardLoad() : file_(bdsmtest::MadeLive(1, bdsmtest::MadeLive::of_record()).table().file()) {
    if (table_.open(file_) != bdsm::Status::ok) return;
    of_board_ = std::make_unique<bdsm::HeapArena>(bdsm::LiveBoard::required_bytes(table_));
    if (board_.init(*of_board_, table_, 48000.0) != bdsm::Status::ok) return;
    of_blocks_ = std::make_unique<bdsm::HeapArena>(bdsm::LiveBlocks::required_bytes(board_, 1));
    if (blocks_.init(*of_blocks_, board_, 1) != bdsm::Status::ok) return;
    of_jobs_ = std::make_unique<bdsm::HeapArena>(bdsm::LivePass::required_bytes(blocks_, kMost) +
                                                 bdsm::LiveSums::required_bytes(blocks_, kMost) +
                                                 bdsm::rt::AheadJob::required_bytes(pads()));
    ready_ = pass_.init(*of_jobs_, blocks_, kMost) == bdsm::Status::ok &&
             sums_.init(*of_jobs_, blocks_, kMost) == bdsm::Status::ok &&
             pad_.init(*of_jobs_, pads()) == bdsm::Status::ok;
    // The solve: a small symmetric matrix, and room for its product.
    const auto rows = static_cast<std::size_t>(board_.rows());
    strips_ = bdsm::la::SymmetricStrips(board_.rows());
    matrix_.assign(strips_.numbers(), 0.0), answer_.assign(strips_.answers(), 0.0);
    for (int i = 0; i < board_.rows(); ++i)
      for (int j = 0; j <= i; ++j) strips_.add_to(matrix_.data(), i, j, 1e-3 / (1.0 + i - j));
    moves_.assign(static_cast<std::size_t>(strips_.rows()), 0.0), solved_ = moves_;
    for (int t = 0; t < kForces; ++t)
      for (std::size_t i = 0; i < rows; ++i)
        force_.push_back(std::sin(6.2831853 * (55.0 + 37.0 * static_cast<double>(i)) * t / 48000.0));
  }

  /// The board and its jobs were built.
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// Its jobs on the crew's pools, for a play. Off the audio thread; unbind() before the crew goes.
  [[nodiscard]] bool bind(Crew& crew, const Play& play) {
    unbind();
    bool ok = true;
    if (play.strings > 1)
      ok = sums_.bind<bdsm::pools::TimedSpin>(crew.pool()) == bdsm::Status::ok &&
           pad_.bind<bdsm::pools::TimedSpin>(crew.pool()) == bdsm::Status::ok;
    if (play.beside > 0) ok = ok && pass_.bind<bdsm::pools::TimedSpin>(crew.beside()) == bdsm::Status::ok;
    return ok;
  }
  void unbind() {
    sums_.finish(), pass_.settle();
    sums_.unbind(), pass_.unbind(), pad_.unbind();
  }

  /// A host's block of n samples as `play` says, on the caller's thread; into `times` where `logged`. False
  /// where the second pool refused its block.
  bool block(Crew& crew, const Play& play, int n, bool logged, Times& times) noexcept BDSM_NONBLOCKING {
    const int board = play.beside + 1;
    pad_us_ = play.pad_us * kStringsBlock / kPads;
    for (int s = 0; s < n; ++s) {
      if (s % kStringsBlock == 0) {
        sums_.finish();
        if (play.pad_us > 0.0) (void)pad_.open(play.strings), pad_.close();
        if (s == 0) {  // the second pool is woken after the first has its cores
          if (!crew.begin_beside()) return false;
          (void)pass_.ask(board);
        }
      }
      if (s % kB == 0) {
        const std::uint64_t t0 = watch_.now();
        (void)pass_.begin(board);
        const int left = pass_.job().left_to_caller();
        if (play.alone && play.beside > 0)
          while (!pass_.job().done()) bdsm::rt::cpu_relax();
        if (logged) {
          const double us = watch_.us(t0, watch_.now());
          keep(play.alone ? times.pass_us : times.edge_us, us);
          times.units += blocks_.units(), times.left += left;
        }
      }
      if (play.alone) continue;
      sums_.free_moves(moves_.data());
      (void)sums_.push(solve(), play.strings);
    }
    return true;
  }

 private:
  static constexpr int kB = bdsm::LiveBlocks::kSamples;
  static constexpr int kMost = 8;     ///< participants of a job, at most
  static constexpr int kForces = 64;  ///< samples of forces in the table

  BDSM_POOLS_ESCAPE_BEGIN
  /// A push_back into reserved room.
  static void keep(std::vector<double>& to, double x) noexcept BDSM_NONBLOCKING {
    if (to.size() < to.capacity()) to.push_back(x);
  }
  BDSM_POOLS_ESCAPE_END

  /// The next sample's forces: from the table, and a little of what the matrix makes of the free moves.
  const double* solve() noexcept BDSM_NONBLOCKING {
    const double* const e = moves_.data();
    double* const y = answer_.data();
    for (double& x : answer_) x = 0.0;
    for (int s = 0; s < strips_.strips(); ++s) strips_.add<1>(s, matrix_.data(), &e, &y);
    const auto rows = static_cast<std::size_t>(board_.rows());
    const double* const f = &force_[sample_ * rows];
    for (std::size_t i = 0; i < rows; ++i) solved_[i] = f[i];
    strips_.finish(y, solved_.data());
    sample_ = (sample_ + 1) % kForces;
    return solved_.data();
  }
  /// The strings' own work: kPads pieces of pad_us_ microseconds each.
  bdsm::rt::AheadSpec pads() noexcept {
    bdsm::rt::AheadSpec s;
    s.ctx = this;
    s.prepare = s.finish = s.join = [](void*, int, int) noexcept BDSM_NONBLOCKING {};
    s.unit = [](void* c, int p, int) noexcept BDSM_NONBLOCKING { static_cast<BoardLoad*>(c)->work(p); };
    s.groups = 1;
    s.units_of = [](const void*, int) noexcept { return kPads; };
    s.cost_of = [](const void*, int) noexcept { return 1; };
    s.max_participants = kMost;
    return s;
  }
  /// Multiply-adds on numbers of its own until the time is over.
  void work(int p) noexcept BDSM_NONBLOCKING {
    double* const x = numbers_[p];
    for (const std::uint64_t t0 = watch_.now(); watch_.us(t0, watch_.now()) < pad_us_;)
      for (int k = 0; k < 4; ++k)
        for (int i = 0; i < kNumbers; ++i) x[i] = 0.5 * x[i] + 1e-3;
  }

  const Stopwatch& watch_ = stopwatch();
  std::vector<std::byte> file_;
  bdsm::ModeTable table_;
  std::unique_ptr<bdsm::HeapArena> of_board_, of_blocks_, of_jobs_;
  bdsm::LiveBoard board_;
  bdsm::LiveBlocks blocks_;
  bdsm::la::SymmetricStrips strips_;
  std::vector<double> matrix_, answer_, moves_, solved_, force_;
  std::size_t sample_ = 0;  ///< of the forces' table
  double pad_us_ = 0.0;     ///< a piece of the strings' work
  static constexpr int kNumbers = 256;
  alignas(bdsm::rt::kSharingGranule) double numbers_[kPads][kNumbers] = {};
  bool ready_ = false;
  bdsm::LivePass pass_;  ///< the jobs last: their ends wait for the workers
  bdsm::LiveSums sums_;
  bdsm::rt::AheadJob pad_;
};

}  // namespace bdsmbench
