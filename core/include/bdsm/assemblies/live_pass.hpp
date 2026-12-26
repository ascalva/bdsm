#pragma once
// -- Assemblies / LivePass: the live board's modes on a group of threads of their own -----------------------
// OBJECT:    LiveBlocks's pass over the modes as a job that runs a block ahead (rt/ahead_job.hpp): while
//            the strings play the four samples of one block, other threads work out how the board would move
//            in the next one if nobody pushed it.
// INVARIANT: the same bits as LiveBlocks alone on one thread, whoever does the pass, however late, and
//            whatever the host's buffers are; no block begins before its pass is done.
// ENFORCED:  test: test_live_pass.cpp (the bits against one thread for 1 to 8 participants, workers late,
//            absent or stopped at random, blocks that lie across the pool's); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0012 6.2 (the two groups of threads), 9 (test 8: the same bits); live_blocks.hpp (what a
//            pass does, in which pieces, and why it can be a block ahead); rt/ahead_job.hpp (who takes which
//            piece); pools/block_pool.hpp (the threads).
//
// The strings' group and the board's:
//
//   strings' threads | block b: four samples        | block b + 1                  |
//   begin(P)         ^ needs the pass for b         ^ needs the pass for b + 1
//   board's threads  |  pass for b + 1  | spinning  |  pass for b + 2  | spinning  |
//
// On the piano's table a pass is some 110 us of one core's work, and four samples last 83 us at 48 kHz: it
// needs two threads at least. Its bands and units are the job's groups and units, with LiveBlocks's own
// estimates of their cost.
//
// Not here: the board's group itself, and who wakes it; what the strings do with the block (LiveBlocks's
// samples' side, which stays the caller's).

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

}  // namespace bdsm
#endif  // !BDSM_EMBEDDED
