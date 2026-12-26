#pragma once
// -- Assemblies / LivePass, LiveSums: the live board's work on two groups of threads ------------------------
// OBJECT:    two jobs that are due later (rt/ahead_job.hpp), made of LiveBlocks's pieces. LivePass: while the
//            strings play the four samples of one block, threads of the board's own work out how the board
//            would move in the next one if nobody pushed it. LiveSums: while one of the strings' threads
//            solves a sample, the others add up what the last pushes do from the next sample but one on.
// INVARIANT: the same bits as LiveBlocks alone on one thread, whoever does the work, however late, and
//            whatever the host's buffers are; no block begins before its pass is done, and no sample is
//            solved without all that earlier pushes do in it.
// ENFORCED:  test: test_live_pass.cpp (the bits against one thread for 1 to 8 participants, workers late,
//            absent or stopped at random, blocks that lie across the pool's); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0012 6.2 (the two groups of threads), 9 (test 8: the same bits); live_blocks.hpp (what a
//            pass does, in which pieces, why it can be a block ahead, and which sums can wait);
//            rt/ahead_job.hpp (who takes which piece); pools/block_pool.hpp (the threads).
//
// The caller, which solves the samples, and the two groups:
//
//   the caller       | begin  0      1      2      3    | begin  0 (samples of the next block) ...
//   strings' threads |                |sums |           |sums |
//   board's threads  |  pass for the next block |       |  pass for the one after it |
//
// Each group has its own executor. The board's threads sit on the chip's other core cluster and meet the
// caller once in four samples; the strings' threads share its cache and meet it once in two. On the piano's
// table a pass is some 110 us of one core's work, and four samples last 83 us at 48 kHz: it needs two threads
// at least. The sums of a pair of pushes are 6 to 10 us of one core's.
//
// Not here: the threads themselves, and who wakes them; what the strings do with the samples.

#include <cstddef>

#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/ahead_job.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#if !defined(BDSM_EMBEDDED)
namespace bdsm {

/// The pass of one LiveBlocks, as a job for a group of threads (the overview). It holds no numbers of its
/// own; the blocks and the arena must outlive it. The caller's thread, for each block of four samples:
///
///   begin(P)
///   4 times: blocks.free_moves(a); solve; blocks.push(f)
///
/// and settle() before anyone touches the blocks' state. Neither copyable nor movable: the job holds its
/// address.
class LivePass {
 public:
  LivePass() noexcept = default;
  LivePass(const LivePass&) = delete;
  LivePass& operator=(const LivePass&) = delete;

  // -- Plan time --------------------------------------------------------------------------------------------

  /// The arena bytes that init() takes; 0 if it would refuse.
  [[nodiscard]] static std::size_t required_bytes(LiveBlocks& b, int max_participants) noexcept {
    LivePass x;
    x.blocks_ = &b;
    return fits(b) ? rt::AheadJob::required_bytes(x.spec(max_participants)) : 0;
  }
  /// The passes of b, which stands at a block's edge, for at most max_participants threads, the caller among
  /// them. invalid_argument for blocks that are not ready() or have no look-ahead, or a number outside 1 ..
  /// AheadJob::kMaxParticipants; out_of_memory for an arena too small. Either leaves it unusable.
  Status init(Arena& arena, LiveBlocks& b, int max_participants) noexcept {
    blocks_ = &b;
    audited_ = false;
    if (!fits(b)) return Status::invalid_argument;
    return job_.init(arena, spec(max_participants));
  }
  /// Its threads: ex's workers, which wait as Wait does (AheadJob::bind, with its rules).
  template <rt::WaitPolicy Wait>
  Status bind(rt::Executor& ex) noexcept {
    return job_.bind<Wait>(ex);
  }
  /// No threads but the caller's. Off the audio thread, after settle().
  void unbind() noexcept { job_.unbind(); }
  /// The job, for what it tells of itself.
  [[nodiscard]] const rt::AheadJob& job() const noexcept { return job_; }

  // -- The caller's thread, block by block ------------------------------------------------------------------

  /// The next block begins, and the pass for the one after it is open to workers 1, ..., participants - 1.
  /// What they have left of this block's own pass is done here first; the first block after settle() has no
  /// block before it, and all threads do its pass now. audit: the pass that is opened keeps the books of the
  /// pushes that it takes in, for LiveBlocks::audit() after the next begin(). Returns as AheadJob::open.
  Status begin(int participants, bool audit = false) noexcept BDSM_NONBLOCKING {
    if (!job_.is_open()) {
      audited_ = audit;
      if (const Status s = job_.open(participants); !job_.is_open()) return s;
    }
    job_.close();
    if (audited_) blocks_->close_books();
    blocks_->begin();
    audited_ = audit;
    return job_.open(participants);
  }
  /// Offer the open pass to the workers of a pool that has begun a new block of its own (AheadJob::ask).
  Status ask(int participants) noexcept BDSM_NONBLOCKING { return job_.ask(participants); }
  /// After a block's last push: the pass under way is finished, and every push is in the modes
  /// (LiveBlocks::settle). Then the state can be read or set, and the next begin() starts anew from it.
  void settle() noexcept BDSM_NONBLOCKING {
    job_.close();
    if (blocks_ != nullptr) blocks_->settle();
  }

 private:
  /// Blocks that have a pass ahead of their samples.
  static bool fits(const LiveBlocks& b) noexcept { return b.ready() && b.ahead() == 1; }
  /// The pass's pieces (LiveBlocks's), with this object as their context.
  rt::AheadSpec spec(int max_participants) noexcept {
    rt::AheadSpec s;
    s.ctx = this;
    s.prepare = [](void* c, int b, int) noexcept BDSM_NONBLOCKING { of(c).blocks_->prepare(b); };
    s.unit = [](void* c, int p, int) noexcept BDSM_NONBLOCKING {
      if (of(c).audited_)
        of(c).blocks_->unit<true>(p);
      else
        of(c).blocks_->unit(p);
    };
    s.finish = [](void* c, int b, int) noexcept BDSM_NONBLOCKING { of(c).blocks_->finish(b); };
    s.join = [](void* c, int, int) noexcept BDSM_NONBLOCKING { of(c).blocks_->join(); };
    s.groups = blocks_->bands();
    s.units_of = [](const void* c, int b) noexcept {
      return static_cast<const LivePass*>(c)->blocks_->units_of_band(b);
    };
    s.cost_of = [](const void* c, int p) noexcept {
      const LiveBlocks& x = *static_cast<const LivePass*>(c)->blocks_;
      const int b = x.band_of(p);
      return x.cost_of(p) + x.cost_of_band(b) / x.units_of_band(b);
    };
    s.max_participants = max_participants;
    return s;
  }
  /// The object behind a piece's context.
  static LivePass& of(void* ctx) noexcept BDSM_NONBLOCKING { return *static_cast<LivePass*>(ctx); }

  LiveBlocks* blocks_ = nullptr;  ///< whose passes these are
  bool audited_ = false;          ///< the pass that is open keeps books: written before it is opened
  rt::AheadJob job_;              ///< last: its end waits for the workers, which read what stands above
};

/// What the pushes on one LiveBlocks do later, as a job for the threads that play the strings (the overview):
/// LiveBlocks::later()'s pieces. It holds no numbers of its own; the blocks and the arena must outlive it.
/// The caller's thread uses its free_moves() and push() in the place of the blocks'. Neither copyable nor
/// movable: the job holds its address.
class LiveSums {
 public:
  LiveSums() noexcept = default;
  LiveSums(const LiveSums&) = delete;
  LiveSums& operator=(const LiveSums&) = delete;

  // -- Plan time --------------------------------------------------------------------------------------------

  /// The arena bytes that init() takes; 0 if it would refuse.
  [[nodiscard]] static std::size_t required_bytes(LiveBlocks& b, int max_participants) noexcept {
    LiveSums x;
    x.blocks_ = &b;
    return b.ready() ? rt::AheadJob::required_bytes(x.spec(max_participants)) : 0;
  }
  /// The sums of b, which has no pushes yet or stands at a block's edge, for at most max_participants
  /// threads, the caller among them. invalid_argument for blocks that are not ready() or a number outside 1
  /// .. AheadJob::kMaxParticipants; out_of_memory for an arena too small. Either leaves it unusable.
  Status init(Arena& arena, LiveBlocks& b, int max_participants) noexcept {
    blocks_ = &b;
    if (!b.ready()) return Status::invalid_argument;
    return job_.init(arena, spec(max_participants));
  }
  /// Its threads: ex's workers, which wait as Wait does (AheadJob::bind, with its rules).
  template <rt::WaitPolicy Wait>
  Status bind(rt::Executor& ex) noexcept {
    return job_.bind<Wait>(ex);
  }
  /// No threads but the caller's. Off the audio thread, after finish().
  void unbind() noexcept { job_.unbind(); }
  /// The job, for what it tells of itself.
  [[nodiscard]] const rt::AheadJob& job() const noexcept { return job_; }

  // -- The caller's thread, sample by sample ----------------------------------------------------------------

  /// LiveBlocks::free_moves(), after the sums that this sample needs.
  void free_moves(double* a) noexcept BDSM_NONBLOCKING {
    // The sample right after a pair of pushes needs none of the pair's pieces; the one behind it does.
    if (wait_a_sample_)
      wait_a_sample_ = false;
    else
      job_.close();
    blocks_->free_moves(a);
  }
  /// LiveBlocks::push(), with its pieces open to workers 1, ..., participants - 1. Returns as AheadJob::open;
  /// ok when there are no pieces.
  template <bool Audit = false>
  Status push(const double* f, int participants) noexcept BDSM_NONBLOCKING {
    if (!blocks_->push_now<Audit>(f)) return Status::ok;
    wait_a_sample_ = true;
    return job_.open(participants);
  }
  /// The sums under way are finished: before anyone but the caller's samples touches the blocks' state, and
  /// before another job is given to the same executor.
  void finish() noexcept BDSM_NONBLOCKING {
    job_.close();
    wait_a_sample_ = false;
  }

 private:
  /// The pieces, as the units of one group that has nothing to prepare or to finish.
  rt::AheadSpec spec(int max_participants) noexcept {
    rt::AheadSpec s;
    s.ctx = this;
    s.prepare = s.finish = s.join = [](void*, int, int) noexcept BDSM_NONBLOCKING {};
    s.unit = [](void* c, int p, int) noexcept BDSM_NONBLOCKING {
      static_cast<LiveSums*>(c)->blocks_->later(p);
    };
    s.groups = 1;
    s.units_of = [](const void* c, int) noexcept {
      return static_cast<const LiveSums*>(c)->blocks_->later_pieces();
    };
    s.cost_of = [](const void* c, int p) noexcept {
      return static_cast<const LiveSums*>(c)->blocks_->cost_of_later(p);
    };
    s.max_participants = max_participants;
    return s;
  }

  LiveBlocks* blocks_ = nullptr;  ///< whose sums these are
  bool wait_a_sample_ = false;    ///< pieces have been opened, and the next sample doesn't need them
  rt::AheadJob job_;              ///< last: its end waits for the workers, which read what stands above
};

}  // namespace bdsm
#endif  // !BDSM_EMBEDDED
