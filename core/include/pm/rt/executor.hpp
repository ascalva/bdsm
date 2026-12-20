#pragma once
// The core's executor interface (ADR-0003 5.2, with 5.2's protocol note of 2026-12-19; the P3 plan,
// P3.2). The core describes parallel work and the front ends own the threads (5.1): a job is a
// function every participant calls, the caller (participant 0, the audio thread) and up to P - 1
// workers, and the job code (job.hpp) shares its units out through claims and counts, so its
// results never depend on how many run it, who runs which unit, or when they arrive.
//
// - Executor: the interface every pool implements, called once per job and once per block, never
//   per sample (so DESIGN.md's rule against virtual calls in per-sample loops holds).
// - BlockGate: the refusals every executor makes, written once.
// - SerialExecutor: P = 1, fn on the caller, touching no atomic (the Cortex-M7's only executor).
// - JobSlots: the descriptor's two slots and their sequence lock, the one implementation every pool
//   reuses, so ThreadSanitizer and its stress test check it once. Not on the Cortex-M7.
//
// Rules for callers: one caller per executor (R11): run, begin_block and end_block from one thread;
// fn never calls run (R12).

#include <atomic>
#include <cstdint>

#include "pm/config.hpp"
#include "pm/rt/sync.hpp"

namespace pm::rt {

/// The descriptor's kind (15.4); each job function checks it. P3.5 adds tick; multi-tick and
/// multi-block stay reserved.
enum class JobKind : std::uint8_t { step = 0 };

/// What one participant is given (5.2's protocol note, 1(b)). The job code tags its claims with
/// the generation, so it keeps no job counter of its own.
struct JobCall {
  void* ctx = nullptr;       ///< the job's context (Job::ctx)
  void* wait_ctx = nullptr;  ///< the executor's state for its wait policy; null for SpinWait and SerialSync
  std::uint64_t generation = 0;  ///< this job's, 1 .. kMaxGeneration (sync.hpp), increasing per executor
  std::uint64_t fp_control = 0;  ///< the caller's floating-point control (fp_control_copy())
  int participant = 0;           ///< 0 is the caller (the audio thread)
  int participants = 1;          ///< this job's cap, 1 .. max_participants()
  JobKind kind = JobKind::step;
};

/// A job function: nonblocking, as every job body is (5.8, 7.2); one instantiation per wait policy.
using JobFn = void (*)(const JobCall& call) noexcept PM_NONBLOCKING;

struct Job {
  JobFn fn = nullptr;
  void* ctx = nullptr;
  JobKind kind = JobKind::step;
  std::uint64_t fp_control = 0;  ///< fp_control_copy() on the caller, per job (denormal.hpp)
};

/// The executor interface. Every executor refuses misuse as documented here (BlockGate holds the
/// checks): a refused call returns its Status, runs nothing and changes nothing.
class Executor {
 public:
  Executor(const Executor&) = delete;
  Executor& operator=(const Executor&) = delete;

  /// At least 1; 1 is serial. Fixed for the executor's lifetime.
  [[nodiscard]] virtual int max_participants() const noexcept PM_NONBLOCKING = 0;
  /// Opens a block for up to `participants` participants (the caller among them); block_id names it
  /// for the per-block counts (5.8). It may wake parked workers, once per block and only when
  /// participants > 1 and a worker sleeps: the one escape on the real-time path, its notifying body
  /// exempt from -Wfunction-effects and run under __rtsan::ScopedDisabler (5.2's protocol note).
  /// Refused: participants outside 1 .. max_participants() (invalid_argument); a block already open
  /// (not_ready).
  [[nodiscard]] virtual Status begin_block(std::uint64_t block_id,
                                           int participants) noexcept PM_NONBLOCKING = 0;
  /// Closes the open block; workers may park after it. Outside a block, or from inside a job, it
  /// does nothing.
  virtual void end_block() noexcept PM_NONBLOCKING = 0;
  /// Publishes the job as the next generation and runs fn on the caller as participant 0 and on up
  /// to participants - 1 workers. Returns when the job's units are complete (the job code's rule:
  /// participant 0 returns last); never waits for a worker that has not claimed a unit. A job's cap
  /// may exceed its block's: workers the block left parked are absent, which the protocol absorbs.
  /// Refused, in this order: no block open (not_ready); participants outside 1 ..
  /// max_participants(), or no fn (invalid_argument); a call from inside a job, R12, where the
  /// executor can tell (not_ready); the generations spent, kMaxGeneration (not_ready).
  [[nodiscard]] virtual Status run(const Job& job, int participants) noexcept PM_NONBLOCKING = 0;
  /// Blocking, off the audio thread, never concurrently with run: on return no worker is inside any
  /// fn (5.2's protocol note, 1(c)). A job plan calls it before it re-zeroes its words or is
  /// destroyed: a straggler still inside fn would meet re-zeroed claim words or freed memory.
  virtual void quiesce() noexcept = 0;

 protected:
  Executor() noexcept = default;
  ~Executor() = default;  // pools are owned by their concrete type, never deleted through Executor*
};

/// The refusals every executor makes (Executor's documentation), so that each pool refuses alike.
/// Not thread-safe: the caller's (R11).
class BlockGate {
 public:
  /// begin_block's checks; on ok the block is open for `participants`.
  [[nodiscard]] Status begin(int participants, int max_participants) noexcept {
    if (participants < 1 || participants > max_participants) return Status::invalid_argument;
    if (open_) return Status::not_ready;
    open_ = true;
    participants_ = participants;
    return Status::ok;
  }
  /// end_block's: closes the block (nothing outside one).
  void end() noexcept {
    open_ = false;
    participants_ = 0;
  }
  /// run's first checks (the executor adds R12's and the generation limit).
  [[nodiscard]] Status admit(const Job& job, int participants, int max_participants) const noexcept {
    if (!open_) return Status::not_ready;
    if (participants < 1 || participants > max_participants || job.fn == nullptr) {
      return Status::invalid_argument;
    }
    return Status::ok;
  }
  [[nodiscard]] bool open() const noexcept { return open_; }
  /// The open block's participants, 0 outside a block.
  [[nodiscard]] int participants() const noexcept { return participants_; }

 private:
  bool open_ = false;
  int participants_ = 0;
};

/// The serial executor: P = 1, fn on the caller with SerialSync (job.hpp), touching no atomic.
/// begin_block wakes nobody and quiesce has nothing to wait for. Its generations start after
/// `last_generation` (0 by default; tests start near kMaxGeneration).
class SerialExecutor final : public Executor {
 public:
  explicit SerialExecutor(std::uint64_t last_generation = 0) noexcept : generation_(last_generation) {}

  [[nodiscard]] int max_participants() const noexcept PM_NONBLOCKING override { return 1; }
  [[nodiscard]] Status begin_block(std::uint64_t /*block_id*/,
                                   int participants) noexcept PM_NONBLOCKING override {
    return gate_.begin(participants, 1);
  }
  void end_block() noexcept PM_NONBLOCKING override {
    if (!running_) gate_.end();
  }
  [[nodiscard]] Status run(const Job& job, int participants) noexcept PM_NONBLOCKING override {
    const Status s = gate_.admit(job, participants, 1);
    if (s != Status::ok) return s;
    if (running_) return Status::not_ready;  // R12: fn called run
    if (generation_ >= kMaxGeneration) return Status::not_ready;
    ++generation_;
    running_ = true;
    job.fn(JobCall{job.ctx, nullptr, generation_, job.fp_control, 0, 1, job.kind});
    running_ = false;
    return Status::ok;
  }
  void quiesce() noexcept override {}

  /// The last generation run (0 before the first job, or the constructor's argument).
  [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
  [[nodiscard]] bool in_block() const noexcept { return gate_.open(); }

 private:
  BlockGate gate_;
  std::uint64_t generation_;
  bool running_ = false;
};

#if !defined(PM_EMBEDDED)
/// A published job as a worker reads it from JobSlots.
struct PublishedJob {
  JobFn fn = nullptr;
  void* ctx = nullptr;
  void* wait_ctx = nullptr;
  std::uint64_t generation = 0;
  std::uint64_t fp_control = 0;
  int participants = 0;
  JobKind kind = JobKind::step;

  /// The call participant `participant` makes of it.
  [[nodiscard]] JobCall call(int participant) const noexcept {
    return JobCall{ctx, wait_ctx, generation, fp_control, participant, participants, kind};
  }
};

/// The default reader hook of JobSlots::read: nothing. A test hook is called with the generation
/// read, between the reader's field loads, and can hold the reader there (the positive control).
struct NoReadHook {
  void operator()(std::uint64_t /*generation*/) const noexcept {}
};

/// The descriptor's two slots and their sequence lock (5.2 items 1-2; read-protocol 3.3), the one
/// implementation every pool uses. The caller publishes generation g + 1 into slot (g + 1) & 1, the
/// slot generation g - 1 used, so a reader of g still finds its own slot intact; a reader that
/// loses the race to a second publish discards what it read and retries.
/// - Publish (the caller only): a release fence; relaxed stores of the fields; a release store of
///   the generation.
/// - Read (any worker): an acquire load of the generation; relaxed loads of the slot's fields; an
///   acquire fence; the generation re-loaded, and the read discarded unless it is unchanged.
/// If a reader's field load saw any store of a later publish, the publisher's release fence (after
/// its earlier generation stores) synchronizes with the reader's acquire fence, so the re-load sees
/// a later generation and the read is discarded: no reader acts on a torn descriptor. Every field
/// is an atomic, so ThreadSanitizer, which models no standalone fence, has nothing to report, and no
/// non-atomic data relies on the fences (R7). The sequence lock matters beside the tickets: a torn
/// fn and ctx would run one job's code on another's data, which no claim prevents.
class JobSlots {
 public:
  /// Generations start after `last_generation` (0 by default; tests start near kMaxGeneration).
  explicit JobSlots(std::uint64_t last_generation = 0) noexcept
      : generation_(last_generation), first_(last_generation), last_(last_generation) {}
  JobSlots(const JobSlots&) = delete;
  JobSlots& operator=(const JobSlots&) = delete;

  /// The caller: publishes the job for `participants` with the policy state `wait_ctx`, and returns
  /// its generation; 0, publishing nothing, once kMaxGeneration has been published.
  [[nodiscard]] std::uint64_t publish(const Job& job, int participants,
                                      void* wait_ctx) noexcept PM_NONBLOCKING {
    if (last_ >= kMaxGeneration) return 0;
    const std::uint64_t g = last_ + 1;
    Slot& s = slots_[g & 1U];
    std::atomic_thread_fence(std::memory_order_release);
    s.fn.store(job.fn, std::memory_order_relaxed);
    s.ctx.store(job.ctx, std::memory_order_relaxed);
    s.kind.store(job.kind, std::memory_order_relaxed);
    s.wait_ctx.store(wait_ctx, std::memory_order_relaxed);
    s.fp_control.store(job.fp_control, std::memory_order_relaxed);
    s.participants.store(participants, std::memory_order_relaxed);
    generation_.store(g, std::memory_order_release);
    last_ = g;
    return g;
  }

  /// A worker: reads the latest published job into `out`. False, leaving `out` alone, when nothing
  /// has been published or the read was torn by a later publish (retry). `hook(generation)` runs
  /// between the field loads; the default does nothing.
  template <class Hook = NoReadHook>
  [[nodiscard]] bool read(PublishedJob& out, Hook&& hook = Hook{}) const noexcept PM_NONBLOCKING {
    const std::uint64_t g = generation_.load(std::memory_order_acquire);
    if (g == first_) return false;
    const Slot& s = slots_[g & 1U];
    PublishedJob d;
    d.fn = s.fn.load(std::memory_order_relaxed);
    d.ctx = s.ctx.load(std::memory_order_relaxed);
    d.kind = s.kind.load(std::memory_order_relaxed);
    hook(g);
    d.wait_ctx = s.wait_ctx.load(std::memory_order_relaxed);
    d.fp_control = s.fp_control.load(std::memory_order_relaxed);
    d.participants = s.participants.load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (generation_.load(std::memory_order_relaxed) != g) return false;  // the sequence lock's re-check
    d.generation = g;
    out = d;
    return true;
  }

  /// The latest published generation (acquire), or the constructor's argument before any publish.
  [[nodiscard]] std::uint64_t generation() const noexcept {
    return generation_.load(std::memory_order_acquire);
  }

 private:
  struct alignas(kSharingGranule) Slot {
    std::atomic<JobFn> fn{nullptr};
    std::atomic<void*> ctx{nullptr};
    std::atomic<void*> wait_ctx{nullptr};
    std::atomic<std::uint64_t> fp_control{0};
    std::atomic<int> participants{0};
    std::atomic<JobKind> kind{JobKind::step};
  };

  alignas(kSharingGranule) std::atomic<std::uint64_t> generation_;
  const std::uint64_t first_;  // the generation before the first publish
  std::uint64_t last_;         // the caller's copy of generation_ (only the caller stores it)
  Slot slots_[2];
};
#endif  // !PM_EMBEDDED

}  // namespace pm::rt
