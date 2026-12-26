#pragma once
// -- Assemblies / LivePass: the live board's passes on a group of threads of their own ---------------------
// OBJECT:    a job that is due later (rt/ahead_job.hpp), made of the pieces that a pass of LiveBlocks or
//            LiveBody comes in: while the strings play the four samples of one block, threads of the board's
//            own work out how the board would move in a coming one if nobody pushed it.
// INVARIANT: the same bits as on one thread, whoever does the work, however late, and whatever the host's
//            buffers are; no block begins before its pass is done.
// ENFORCED:  test: test_live_pass.cpp (the bits against one thread for 1 to 5 participants, workers late,
//            absent or stopped at random, blocks that lie across the pool's); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0012 6.2 (the two groups of threads), 9 (test 8: the same bits); live_blocks.hpp (what a
//            pass does, in which pieces, and why it can be blocks ahead); live_body.hpp (the same for the
//            whole board under the strings); live_ahead.hpp (that board with this job); rt/ahead_job.hpp (who
//            takes which piece); pools/block_pool.hpp (the threads).
//
// The caller, which solves the samples, and the board's group, with the passes two blocks ahead:
//
//   the caller        | block b:  0   1   2   3      | block b + 1:  0   1   2   3      | block b + 2 ...
//   the board's own   |  the pass for b + 1, then the one for b + 2, as soon as each is open
//
// The group sits on the chip's other core cluster and meets the caller once in four samples, while the
// strings' threads share the caller's cache and meet it in every one. On the piano's table a pass is some
// 120 us of one core's work, and four samples last 83 us at 48 kHz: it needs two threads at least.
//
// Why two blocks. The strings above play in blocks of sixteen samples, and between two of them their threads
// are at the strings and ask for no sample of the board. With one block of look-ahead the board's threads
// then do the one pass that is open and wait. With two there is another behind it, and they go over to it by
// themselves: the caller need not come by (AheadJob). The price is that a push has more samples to be added
// up for before the modes take it in, on the strings' side. Which of the two is better depends on how many
// threads the board has: live_ahead.hpp.
//
// Not here: the threads themselves, and who wakes them; what the strings do with the samples.

#include <concepts>
#include <cstddef>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/rt/ahead_job.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#if !defined(BDSM_EMBEDDED)
namespace bdsm {

/// A board in blocks whose pass for a coming block comes in pieces: LiveBlocks says what each function does.
template <class B>
concept BoardWithPass = requires(B& b, const B& c, int i) {
  { c.built() } -> std::same_as<bool>;
  { c.ahead() } -> std::same_as<int>;
  { c.passes() } -> std::same_as<std::int64_t>;
  { c.block() } -> std::same_as<std::int64_t>;
  { c.bands() } -> std::same_as<int>;
  { c.units_of_band(i) } -> std::same_as<int>;
  { c.band_of(i) } -> std::same_as<int>;
  { c.cost_of(i) } -> std::same_as<int>;
  { c.cost_of_band(i) } -> std::same_as<int>;
  b.prepare(i);
  b.unit(i);
  b.finish(i);
  b.join();
  b.next_block();
};
/// The passes of one board, as a job for a group of threads (the overview): each pass is a round of the job,
/// and as many are open at a time as the board looks ahead. It holds no numbers of its own; the board and the
/// arena must outlive it. The caller's thread calls begin() where it would call the board's, and finish()
/// before anyone reads or sets the board's state. Neither copyable nor movable: the job holds its address.
template <BoardWithPass B>
class LivePass {
 public:
  LivePass() noexcept = default;
  LivePass(const LivePass&) = delete;
  LivePass& operator=(const LivePass&) = delete;

  // -- Plan time --------------------------------------------------------------------------------------------

  /// The arena bytes that init() takes; 0 if it would refuse.
  [[nodiscard]] static std::size_t required_bytes(B& b, int max_participants) noexcept {
    LivePass x;
    x.board_ = &b;
    return fits(b) ? rt::AheadJob::required_bytes(x.spec(max_participants)) : 0;
  }
  /// The passes of b, which stands at a block's edge, for at most max_participants threads, the caller among
  /// them. invalid_argument for a board that is not built() or has no look-ahead, or a number outside 1 ..
  /// AheadJob::kMaxParticipants; out_of_memory for an arena too small. Either leaves it unusable.
  Status init(Arena& arena, B& b, int max_participants) noexcept {
    board_ = nullptr;
    if (!fits(b)) return Status::invalid_argument;
    board_ = &b, most_ = max_participants;
    const Status s = job_.init(arena, spec(max_participants));
    if (s != Status::ok) board_ = nullptr;
    return s;
  }
  /// Its threads: ex's workers, which wait as Wait does (AheadJob::bind, with its rules). After finish().
  template <rt::WaitPolicy Wait>
  Status bind(rt::Executor& ex) noexcept {
    return job_.bind<Wait>(ex);
  }
  /// No threads but the caller's. Off the audio thread, after finish().
  void unbind() noexcept { job_.unbind(); }
  /// The job, for what it tells of itself, and for one that stands behind it (AheadJob::bind_behind).
  [[nodiscard]] const rt::AheadJob& job() const noexcept { return job_; }
  [[nodiscard]] rt::AheadJob& job() noexcept { return job_; }

  // -- The caller's thread, block by block ------------------------------------------------------------------

  /// turn() and ahead(): the next block begins, and the passes that may then be made are open to workers 1,
  /// ..., participants - 1. Refused, and no block begins, before init() (not_ready) and for participants
  /// outside 1 .. max_participants (invalid_argument).
  Status begin(int participants) noexcept BDSM_NONBLOCKING {
    if (board_ == nullptr) return Status::not_ready;
    if (participants < 1 || participants > most_) return Status::invalid_argument;
    turn(participants);
    return ahead(participants);
  }
  /// The first half: the next block begins. What the workers have left of its pass is done here first; if
  /// nobody has opened that one, as for the first block of all and after the state has been set, it is opened
  /// now. participants: 1 .. max_participants.
  void turn(int participants) noexcept BDSM_NONBLOCKING {
    if (!job_.is_open()) opened_ = board_->passes();  // nobody is at work, so it stands still
    const std::int64_t next = board_->block() + 1;
    while (opened_ <= next) {
      if (job_.open_rounds() == rt::AheadJob::kDepth) job_.close();
      (void)job_.open(participants), ++opened_;
    }
    while (opened_ - job_.open_rounds() <= next) job_.close();
    board_->next_block();
  }
  /// The second: the passes for the blocks up to ahead() blocks after the present one are open. They take in
  /// the forces of the blocks before the present one, whose samples must be done, all of the last one too
  /// (LiveBody: heard() included). Returns AheadJob::open's answer, not_ready also where the pool has no
  /// block open: the passes are open all the same.
  Status ahead(int participants) noexcept BDSM_NONBLOCKING {
    Status s = Status::ok;
    for (; opened_ <= board_->block() + board_->ahead(); ++opened_)
      if (const Status now = job_.open(participants); now != Status::ok) s = now;
    return s;
  }
  /// Offer the open passes to the workers of a pool that has begun a new block of its own (AheadJob::ask).
  Status ask(int participants) noexcept BDSM_NONBLOCKING { return job_.ask(participants); }
  /// The passes under way are finished, and no worker touches the board until the next begin().
  void finish() noexcept BDSM_NONBLOCKING {
    while (job_.is_open()) job_.close();
  }

 private:
  /// A board that has a pass ahead of its samples.
  static bool fits(const B& b) noexcept {
    return b.built() && b.ahead() >= 1 && b.ahead() <= rt::AheadJob::kDepth;
  }
  /// The pass's pieces, with this object as their context.
  rt::AheadSpec spec(int max_participants) noexcept {
    rt::AheadSpec s;
    s.ctx = this;
    s.prepare = [](void* c, int b, int) noexcept BDSM_NONBLOCKING { of(c).board_->prepare(b); };
    s.unit = [](void* c, int p, int) noexcept BDSM_NONBLOCKING { of(c).board_->unit(p); };
    s.finish = [](void* c, int b, int) noexcept BDSM_NONBLOCKING { of(c).board_->finish(b); };
    s.join = [](void* c, int, int) noexcept BDSM_NONBLOCKING { of(c).board_->join(); };
    s.groups = board_->bands();
    s.units_of = [](const void* c, int b) noexcept {
      return static_cast<const LivePass*>(c)->board_->units_of_band(b);
    };
    s.cost_of = [](const void* c, int p) noexcept {
      const B& x = *static_cast<const LivePass*>(c)->board_;
      const int b = x.band_of(p);
      return x.cost_of(p) + x.cost_of_band(b) / x.units_of_band(b);
    };
    s.max_participants = max_participants;
    return s;
  }
  /// The object behind a piece's context.
  static LivePass& of(void* ctx) noexcept BDSM_NONBLOCKING { return *static_cast<LivePass*>(ctx); }

  B* board_ = nullptr;       ///< whose passes these are; none before init()
  int most_ = 0;             ///< max_participants
  std::int64_t opened_ = 0;  ///< how many have been opened, the board's own count of them included
  rt::AheadJob job_;         ///< last: its end waits for the workers, which read what stands above
};

}  // namespace bdsm
#endif  // !BDSM_EMBEDDED
