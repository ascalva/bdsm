#pragma once
// -- Runtime / Executor: how the core's jobs run on threads that the front ends own -------------------------
// OBJECT:    the executor interface (Executor: blocks, jobs, quiesce), what each participant of a job
//            is handed (JobCall), the refusals every executor makes alike (BlockGate), the serial
//            executor (P = 1, the caller alone), and the publication of a job's descriptor to the
//            workers (JobSlots: two slots under a sequence lock).
// INVARIANT: a refused call returns its Status, runs nothing and changes nothing; each run publishes
//            the next generation, and none past kMaxGeneration; no worker acts on a torn descriptor
//            (JobSlots::read accepts a read only if the generation did not move while it read); run()
//            returns once the job function has returned on participant 0 (for a JobPlan: once every
//            unit of the job is complete); after quiesce() no worker is inside any job function; an
//            executor is called once per job and once per block, never per sample.
// ENFORCED:  test: test_executor.cpp's "BlockGate refuses as Executor documents", "SerialExecutor runs
//            fn on the caller and refuses misuse as documented", "JobSlots: publish and read, slots
//            alternating, the generation limit", "JobSlots: a reader held between its field loads
//            while its slot is published over rejects every read (the positive control)" and
//            "JobSlots under a publisher at full rate: no torn tuple accepted" (no ThreadSanitizer
//            report either); the mutant M6b, JobSlots::read without its re-check, accepts torn reads
//            (scripts/mutants/M6b.patch); static: the audio thread's calls are BDSM_NONBLOCKING, which
//            test_executor.cpp's audio_block checks under -Werror=function-effects. One caller per
//            executor (R11) and quiesce() off the audio thread are conventions: nothing checks them.
// SEE:       ADR-0003 5.1 (who owns the threads), 5.2 (the executor interface and the job protocol,
//            with its protocol note of 2026-12-19: JobCall, quiesce, begin_block's wake), 5.3 and 5.8
//            (spinning, parking, the one wake per block); job.hpp (the job function every pool runs);
//            sync.hpp (the generation in the tickets); tests/cpp/test_pool.hpp (the test pool).
//
// The core's executor interface (ADR-0003 5.2, with 5.2's protocol note of 2026-12-19; the P3 plan,
// P3.2). The core describes parallel work and the front ends own the threads (5.1): a job is a
// function every participant calls, the caller (participant 0, the audio thread) and up to P - 1
// workers, and the job code (job.hpp) shares its units out through claims and counts, so its
// results never depend on how many run it, who runs which unit, or when they arrive.
//
// The pools that implement this interface are the front ends': pools/'s RealtimePool, for the plugin, and
// OfflinePool, for bdsmrender and bdsmcore (block_pool.hpp; bindings/python/key_pool.hpp gives each key one),
// and the tests' own (tests/cpp/test_pool.hpp; tests/cpp/job_fixture.hpp's SpinHarness). The executor's
// part is small: hand each participant the job, and know when no worker can still be inside it. Its life
// cycle, per block of audio:
//
//   thread       call                 what it does
//   audio        begin_block(id, P)   opens the block; may wake parked workers (P > 1 and a worker
//                                     asleep): the one escape on the real-time path
//   audio        run(job, P)          per sub-block: publishes the job as the next generation and
//                                     calls fn as participant 0; returns when that call returns
//   each worker  fn(call)             for each job it finds, as one of participants 1 .. P - 1
//   audio        end_block()          closes the block; workers may park after it
//   off audio    quiesce()            waits until no worker is inside any fn (teardown, rebinding)
//
// - Executor: the interface every pool implements, called once per job and once per block, never
//   per sample (so DESIGN.md's rule against virtual calls in per-sample loops holds).
// - BlockGate: the refusals every executor makes, written once.
// - SerialExecutor: P = 1, fn on the caller, touching no atomic (the Cortex-M7's only executor).
// - JobSlots: the descriptor's two slots and their sequence lock, the one implementation every pool
//   reuses, so ThreadSanitizer and its stress test check it once. Not on the Cortex-M7.
//
// Generations. Each run publishes the next generation, 1, 2, ... per executor, and hands it to every
// participant in its JobCall; the job code tags its claims with it (sync.hpp's tickets), so it keeps
// no job counter of its own. A worker still inside an older job (a straggler) finds that job closed
// (its release words at end or past it, its sub-block units claimed) and claims nothing.
// kMaxGeneration (2^44 - 1) is the last; run then refuses.
//
// The descriptor and its sequence lock (JobSlots; ADR-0003 5.2 items 1-2). The caller writes each
// job's descriptor (fn, ctx, kind, wait_ctx, fp_control, participants) into one of two slots and then
// publishes its generation; a worker reads the generation, the slot, and the generation again:
//
//   publish (the caller only), generation g    read (any worker)
//   1  a release fence                         1  g = generation (acquire); nothing if none yet
//   2  the fields into slot g & 1, relaxed     2  the fields of slot g & 1, relaxed
//   3  generation = g (release)                3  an acquire fence
//                                              4  generation (relaxed) == g, or discard and retry
//
// Generation g goes into the slot generation g - 2 used, so a reader of g - 1 still finds its own
// slot intact. A reader discards its read whenever the generation moved while it read: the next
// publish but one rewrites its slot. Why the fences make that sound: if a reader's field load saw
// any store of a later publish, that publish's release fence, which follows the publisher's earlier
// generation stores, synchronizes with the reader's acquire fence, so the reader's second load sees a
// later generation and the read is discarded: no reader acts on a torn descriptor. Every field is an
// atomic, so ThreadSanitizer, which models no standalone fence, has nothing to report, and no
// non-atomic data relies on the fences (job.hpp's rule R7). The sequence lock matters beside the
// tickets: a torn fn and ctx would run one job's code on another's data, which no claim prevents.
//
// Rules for callers: one caller per executor (R11): run, begin_block and end_block from one thread;
// fn never calls run (R12). quiesce() runs off the audio thread, never while run() runs.
//
// Not here: the job function and its protocol (job.hpp); the words and wait policies (sync.hpp);
// parking (pools/include/bdsm/pools/park_wait.hpp); the pools' threads, real-time policy and workgroups
// (ADR-0003 5.6).

#include <atomic>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsm::rt {

// ===========================================================================================================
// A job, and what each participant is handed
// ===========================================================================================================

/// The descriptor's kind (ADR-0003 15.4): what the job's work is due by. Every executor carries it to every
/// participant; each job function takes its own kind and refuses any other, claiming nothing and returning.
/// Jobs of several kinds may share a block: each run() takes the executor's next generation, whatever its
/// kind, so no claim ticket of one matches another's (a ticket's own kind bits name a phase kind, not the
/// job's). Test: test_pool.cpp's "jobs of two kinds in one block: each job's results, whatever runs beside
/// it", which publishes a tick-kind job of its own between a JobPlan's.
enum class JobKind : std::uint8_t {
  step = 0,   ///< the per-sample step: a JobPlan's samples
  tick = 1,   ///< reserved for jobs whose result is due at their own control tick: claimed units, as a step's
  ahead = 2,  ///< work in rounds that the caller allows, and may need only later (ahead_job, list_job.hpp)
};
// Multi-tick and multi-block jobs stay reserved too, with a protocol that claims nothing (15.3, item 6).

/// What one participant is given (5.2's protocol note, 1(b)). The job code tags its claims with
/// the generation, so it keeps no job counter of its own.
struct JobCall {
  void* ctx = nullptr;       ///< the job's context (Job::ctx)
  void* wait_ctx = nullptr;  ///< the executor's state for its wait policy; null for SpinWait and SerialSync
  std::uint64_t generation = 0;  ///< this job's, 1 .. kMaxGeneration (sync.hpp), increasing per executor
  std::uint64_t fp_control = 0;  ///< the caller's floating-point control (fp_control_copy())
  int participant = 0;           ///< 0 is the caller (the audio thread)
  int participants = 1;          ///< this job's cap, 1 .. max_participants()
  JobKind kind = JobKind::step;  ///< the job's kind; the job function checks it
  /// Which group of cores with a cache of its own the participant is on, 0, 1, ... in the order of the cores;
  /// 0 as well if the executor does not know. Only a hint for who should do what (list_job.hpp, "Two ends"):
  /// it may be out of date, and no result may hang on it.
  int core_group = 0;
};

/// A job function: nonblocking, as every job body is (5.8, 7.2); one instantiation per wait policy.
using JobFn = void (*)(const JobCall& call) noexcept BDSM_NONBLOCKING;

/// What the caller hands run(): the function every participant calls, its context, its kind, and the
/// caller's floating-point control, read per job, which each worker loads at its first claim
/// (denormal.hpp; job.hpp's rule R9).
struct Job {
  JobFn fn = nullptr;            ///< called once per participant; run() refuses a job without one
  void* ctx = nullptr;           ///< passed through to every call (JobPlan: the plan itself)
  JobKind kind = JobKind::step;  ///< the job's kind
  std::uint64_t fp_control = 0;  ///< fp_control_copy() on the caller, per job (denormal.hpp)
};

// ===========================================================================================================
// The executor interface
// ===========================================================================================================

/// The executor interface. Every executor refuses misuse as documented here (BlockGate holds the
/// checks): a refused call returns its Status, runs nothing and changes nothing.
/// A pool owns its threads and is owned by its concrete type (the plugin, a binding, a test). Its
/// audio-thread functions are BDSM_NONBLOCKING and are called from one thread (R11).
class Executor {
 public:
  /// Not copyable: an executor owns threads and their state.
  Executor(const Executor&) = delete;
  Executor& operator=(const Executor&) = delete;

  /// At least 1; 1 is serial. Fixed for the executor's lifetime.
  [[nodiscard]] virtual int max_participants() const noexcept BDSM_NONBLOCKING = 0;
  /// Opens a block for up to `participants` participants (the caller among them); block_id names it
  /// for the per-block counts (5.8). It may wake parked workers, once per block and only when
  /// participants > 1 and a worker sleeps: the one escape on the real-time path, its notifying body
  /// exempt from -Wfunction-effects and run under __rtsan::ScopedDisabler (5.2's protocol note).
  /// Refused: participants outside 1 .. max_participants() (invalid_argument); a block already open
  /// (not_ready).
  /// "A worker sleeps" is decided with the fence pairing ParkWait uses, so a worker that parks just
  /// as the block starts is not skipped: begin_block advances the block word, makes a seq_cst fence,
  /// then reads the sleeper count; a worker counts itself, makes a seq_cst fence, reloads the block
  /// word and waits only on the value it loaded (the test pool's begin_block does so).
  [[nodiscard]] virtual Status begin_block(std::uint64_t block_id,
                                           int participants) noexcept BDSM_NONBLOCKING = 0;
  /// Closes the open block; workers may park after it. Outside a block, or from inside a job, it
  /// does nothing.
  virtual void end_block() noexcept BDSM_NONBLOCKING = 0;
  /// Publishes the job as the next generation and runs fn on the caller as participant 0 and on up
  /// to participants - 1 workers. Returns when the job's units are complete (the job code's rule:
  /// participant 0's fn returns only once every unit is complete, JobPlan's end-of-job rule); never
  /// waits for a worker that has not claimed a unit. A job's cap may exceed its block's: workers
  /// the block left parked are absent, which the protocol absorbs. A worker may still be inside fn
  /// after run() returns, finding the job closed and leaving: that is what quiesce() waits for.
  /// It publishes exactly the cap given, in every participant's JobCall: a smaller one could leave a
  /// JobPlan's participant 0 waiting forever, so a pool runs fewer workers only by leaving them out.
  /// Refused, in this order: no block open (not_ready); participants outside 1 ..
  /// max_participants(), or no fn (invalid_argument); a call from inside a job, R12, where the
  /// executor can tell (not_ready); the generations spent, kMaxGeneration (not_ready).
  [[nodiscard]] virtual Status run(const Job& job, int participants) noexcept BDSM_NONBLOCKING = 0;
  /// Blocking, off the audio thread, never concurrently with run: on return no worker is inside any
  /// fn (5.2's protocol note, 1(c)). A job plan calls it before it re-zeroes its words or is
  /// destroyed: a straggler still inside fn would meet re-zeroed claim words or freed memory.
  virtual void quiesce() noexcept = 0;

 protected:
  /// For the concrete pools: Executor is an interface.
  Executor() noexcept = default;
  ~Executor() = default;  // pools are owned by their concrete type, never deleted through Executor*
  // (A protected, non-virtual destructor also keeps a deleting destructor, and with it operator
  // delete, out of the Cortex-M7's build, as Arena's does.)
};

// ===========================================================================================================
// BlockGate: the refusals every executor makes
// ===========================================================================================================

/// The refusals every executor makes (Executor's documentation), so that each pool refuses alike.
/// Not thread-safe: the caller's (R11).
class BlockGate {
 public:
  /// begin_block's checks; on ok the block is open for `participants`.
  /// The cap is checked before the open block, so a bad cap is invalid_argument even inside a block.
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
  /// A job's cap is not compared with its block's: it may exceed it (Executor::run).
  [[nodiscard]] Status admit(const Job& job, int participants, int max_participants) const noexcept {
    if (!open_) return Status::not_ready;
    if (participants < 1 || participants > max_participants || job.fn == nullptr) {
      return Status::invalid_argument;
    }
    return Status::ok;
  }
  /// A block is open.
  [[nodiscard]] bool open() const noexcept { return open_; }
  /// The open block's participants, 0 outside a block.
  [[nodiscard]] int participants() const noexcept { return participants_; }

 private:
  bool open_ = false;     ///< between begin() and end()
  int participants_ = 0;  ///< the open block's cap; 0 outside a block
};

// ===========================================================================================================
// SerialExecutor: P = 1
// ===========================================================================================================

/// The serial executor: P = 1, fn on the caller with SerialSync (job.hpp), touching no atomic.
/// begin_block wakes nobody and quiesce has nothing to wait for. Its generations start after
/// `last_generation` (0 by default; tests start near kMaxGeneration).
/// A JobPlan may also be bound to it with SpinWait, as a P = 1 check of the threaded path (the job
/// code then uses the protocol's words, on one thread). The Cortex-M7's only executor.
class SerialExecutor final : public Executor {
 public:
  /// Generations start after last_generation (0 by default; tests start near kMaxGeneration).
  explicit SerialExecutor(std::uint64_t last_generation = 0) noexcept : generation_(last_generation) {}

  /// 1: the caller alone.
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return 1; }
  /// BlockGate's checks with a maximum of 1; no worker to wake.
  [[nodiscard]] Status begin_block(std::uint64_t /*block_id*/,
                                   int participants) noexcept BDSM_NONBLOCKING override {
    return gate_.begin(participants, 1);
  }
  /// Closes the block, except from inside a job (fn calling it), where it does nothing.
  void end_block() noexcept BDSM_NONBLOCKING override {
    if (!running_) gate_.end();
  }
  /// Refused as Executor::run documents; otherwise the next generation, and fn on the caller as
  /// participant 0 of 1 (no wait policy state: wait_ctx null).
  [[nodiscard]] Status run(const Job& job, int participants) noexcept BDSM_NONBLOCKING override {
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
  /// Nothing to wait for: no worker.
  void quiesce() noexcept override {}

  /// The last generation run (0 before the first job, or the constructor's argument).
  [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
  /// A block is open.
  [[nodiscard]] bool in_block() const noexcept { return gate_.open(); }

 private:
  BlockGate gate_;            ///< the shared refusals
  std::uint64_t generation_;  ///< the last generation run
  bool running_ = false;      ///< inside fn: R12's check, and end_block's
};

#if !defined(BDSM_EMBEDDED)
// ===========================================================================================================
// JobSlots: the descriptor's publication (not on the Cortex-M7)
// ===========================================================================================================

/// A published job as a worker reads it from JobSlots.
struct PublishedJob {
  JobFn fn = nullptr;            ///< Job::fn
  void* ctx = nullptr;           ///< Job::ctx
  void* wait_ctx = nullptr;      ///< the policy state the caller published with it
  std::uint64_t generation = 0;  ///< the generation it was published as
  std::uint64_t fp_control = 0;  ///< Job::fp_control
  int participants = 0;          ///< the job's cap
  JobKind kind = JobKind::step;  ///< Job::kind

  /// The call participant `participant` makes of it.
  [[nodiscard]] JobCall call(int participant) const noexcept {
    return JobCall{ctx, wait_ctx, generation, fp_control, participant, participants, kind};
  }
};

/// The default reader hook of JobSlots::read: nothing. A test hook is called with the generation
/// read, between the reader's field loads, and can hold the reader there (the positive control).
struct NoReadHook {
  /// Does nothing: a reader that nobody holds.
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
/// (The overview has the steps as a table. "read-protocol 3.3" is the gitignored reading
/// artifacts/m3/p3/read-protocol.md that P3's plan was built from.)
class JobSlots {
 public:
  /// Generations start after `last_generation` (0 by default; tests start near kMaxGeneration).
  explicit JobSlots(std::uint64_t last_generation = 0) noexcept
      : generation_(last_generation), first_(last_generation), last_(last_generation) {}
  /// Not copyable: readers hold references to its words.
  JobSlots(const JobSlots&) = delete;
  JobSlots& operator=(const JobSlots&) = delete;

  /// The caller: publishes the job for `participants` with the policy state `wait_ctx`, and returns
  /// its generation; 0, publishing nothing, once kMaxGeneration has been published.
  [[nodiscard]] std::uint64_t publish(const Job& job, int participants,
                                      void* wait_ctx) noexcept BDSM_NONBLOCKING {
    if (last_ >= kMaxGeneration) return 0;
    const std::uint64_t g = last_ + 1;
    Slot& s = slots_[g & 1U];
    // 1. The release fence before the field stores: a reader whose field load sees one of them
    //    synchronizes, through its acquire fence, with everything before this fence, the stores of
    //    the earlier generations included, so its re-check sees the generation has moved. No test
    //    fails without this fence (ThreadSanitizer models no fence): review keeps it (PROGRESS.md,
    //    P3.2's check).
    std::atomic_thread_fence(std::memory_order_release);
    // 2. The fields, relaxed: the generation's release store below orders them for its readers.
    s.fn.store(job.fn, std::memory_order_relaxed);
    s.ctx.store(job.ctx, std::memory_order_relaxed);
    s.kind.store(job.kind, std::memory_order_relaxed);
    s.wait_ctx.store(wait_ctx, std::memory_order_relaxed);
    s.fp_control.store(job.fp_control, std::memory_order_relaxed);
    s.participants.store(participants, std::memory_order_relaxed);
    // 3. Published: a reader that acquires g sees every field above, and the caller's writes before
    //    run() (a JobPlan's inputs), which the job code reads after a claim (job.hpp's R1, R7).
    generation_.store(g, std::memory_order_release);
    last_ = g;
    return g;
  }

  /// A worker: reads the latest published job into `out`. False, leaving `out` alone, when nothing
  /// has been published or the read was torn by a later publish (retry). `hook(generation)` runs
  /// between the field loads; the default does nothing.
  template <class Hook = NoReadHook>
  [[nodiscard]] bool read(PublishedJob& out, Hook&& hook = Hook{}) const noexcept BDSM_NONBLOCKING {
    // 1. The generation, acquired: the fields of its publish are visible from here.
    const std::uint64_t g = generation_.load(std::memory_order_acquire);
    if (g == first_) return false;
    const Slot& s = slots_[g & 1U];
    // 2. The fields, relaxed, into a local copy (out is written only once the read is known whole).
    PublishedJob d;
    d.fn = s.fn.load(std::memory_order_relaxed);
    d.ctx = s.ctx.load(std::memory_order_relaxed);
    d.kind = s.kind.load(std::memory_order_relaxed);
    hook(g);
    d.wait_ctx = s.wait_ctx.load(std::memory_order_relaxed);
    d.fp_control = s.fp_control.load(std::memory_order_relaxed);
    d.participants = s.participants.load(std::memory_order_relaxed);
    // 3. The acquire fence, then the generation again: if any field above came from a later
    //    publish, the generation has moved, and the read is discarded. Tests: the positive control
    //    and the full-rate stress test; without this check (the mutant M6b) torn reads are accepted.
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
  /// One descriptor, every field an atomic (relaxed: the generation orders them), on granules of its
  /// own, apart from the other slot and from the generation that workers poll.
  struct alignas(kSharingGranule) Slot {
    std::atomic<JobFn> fn{nullptr};            ///< Job::fn
    std::atomic<void*> ctx{nullptr};           ///< Job::ctx
    std::atomic<void*> wait_ctx{nullptr};      ///< the policy state published with it
    std::atomic<std::uint64_t> fp_control{0};  ///< Job::fp_control
    std::atomic<int> participants{0};          ///< the job's cap
    std::atomic<JobKind> kind{JobKind::step};  ///< Job::kind
  };

  /// The latest published generation: stored by the caller only (release), polled by every worker
  /// (acquire), in a granule only the caller writes (beside first_, a constant, and last_).
  alignas(kSharingGranule) std::atomic<std::uint64_t> generation_;
  const std::uint64_t first_;  ///< the generation before the first publish
  std::uint64_t last_;         ///< the caller's copy of generation_ (only the caller stores it)
  Slot slots_[2];              ///< generation g's descriptor in slots_[g & 1]
};
#endif  // !BDSM_EMBEDDED

}  // namespace bdsm::rt
