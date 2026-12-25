#pragma once
// -- Tests / Job fixture: small executors, and a synthetic job in which mistakes show -----------------------
// OBJECT:    what the tests of the job protocol run (core/include/bdsm/rt/job.hpp: one job shared by several
//            threads). Executors: SpinHarness, the caller and workers that spin; LoneExecutor, room for many
//            participants of which only the caller comes; KindSwap, another executor with its jobs
//            relabelled. Jobs: SynthJob, one to three small clusters that compute in floating point, and
//            TickJob, a small job of the other kind. And HoldWait, a wait policy that can hold a worker;
//            NestedRun, a call to run() from inside a job; and bdsm::rt::JobPlanTestAccess, the tests' way to
//            a plan's protocol words.
// INVARIANT: what SynthJob computes depends on its shape, the jobs' lengths, what a test changes between them
//            (a strike, an overrun) and the caller's floating-point control, never on who runs what, or when:
//            a unit writes its own entries alone, a driver takes its sums in index order, and participant 0
//            mixes the outputs in plan order. So every participant count, cap and timing must give the bits
//            of its serial twin, the same job run in order on one thread. Who ran what is recorded by the
//            participant that ran it, and read once the job is over. SpinHarness adds no order between
//            threads beyond the descriptor's publication and quiesce().
// ENFORCED:  test: test_protocol.cpp ("the synthetic job gives its serial twin's bits with threads, every
//            cap, every job": digest() compared after every job, no scope_violations()), and
//            test_mutants.cpp, where a protocol with one planted defect must fail on this job; static: the
//            jobs' functions are BDSM_NONBLOCKING, checked by -Werror=function-effects wherever the compiler
//            has it, and WaitPolicy<HoldWait>; convention: a TickJob runs with at most 16 participants.
// SEE:       job.hpp (the protocol, its words and its rules R1 to R12), executor.hpp, sync.hpp;
//            job_check.hpp (the serial twin and the checks the tests share); test_pool.hpp (the full test
//            pool: workers that sleep between blocks, seeded disturbances); cluster_job_fixture.hpp (the
//            engine's own clusters in jobs).
//
// What is under test. The engine shares the work of an audio block among threads as jobs. A job's results
// must be those of one thread running it in order, bit for bit ("Level 0", ADR-0003 2.1), however many
// threads take part, whichever of them runs what, and whenever they arrive. So the tests need a job in which
// mistakes change bits, and executors whose behavior is known. This file has both.
//
// The terms, in brief (job.hpp has them in full):
//   participant    a thread in a job: 0 is the caller (in the engine, the audio thread), 1 and up are the
//                  executor's workers. A job's cap says how many may take part; a worker that does not come
//                  is absent, and the others run its share
//   cluster        a group of state stepped sample by sample. Its driver, run by one participant, is the loop
//                  over the samples: serial steps, each of which names the phase to open next
//   phase, unit    a phase is a table of independent units. Any participant may claim one and run it; the
//                  driver waits until all of them are done before its next step
//   scope          how long a claim lasts: one phase; or one sample (the same participant then runs the
//                  unit's parts in the sample's later phases); or the whole job
//   sub-block      a unit claimed once per job: the driver of a cluster other than the first, a trailing unit
//   unit           (it reads what a cluster captures at each sample, behind that cluster's driver), or a
//                  plain one
//   generation     the job's number on its executor: 1, 2, ...
//   straggler      a worker still inside a job that is over
//
// The synthetic job (SynthJob). Participant 0 drives cluster 0; clusters 1 and 2 are driven by whoever claims
// their drivers. One sample of a cluster, as SynthCluster::step runs it:
//
//   stage   the driver's serial step                 then the phase it opens, and what its unit u does
//   0       a = 1e-3 sum(x) + 0.1 scale              rows (4 to 6 units, each claimed for the phase):
//                                                    x[u] = 0.999 x[u] + 1e-3 a (u + 1),
//                                                    then v[u] = 0.5 v[u] + a x[u]
//   1       b = 0.5 sum(v)                           open (3 units, each claimed for the sample):
//                                                    y[u] = b (u + 1) + 0.25 z[u]
//   2       c = 0.25 sum(y)                          continue (the same 3, each on the participant that
//                                                    opened it): z[u] = 0.5 y[u] + 1e-2 c (u + 1)
//   3       d = sum(z) + 0.125 sum(w); bits of d     pass (2 units, each claimed for the phase):
//           give the number of passes, 1 to 3        w[u] = 0.75 w[u] + 1e-3 d (u + 1)
//   4 ...   d = 0.5 d + 1e-2 sum(w)                  the next pass, while one is left; after the last, none:
//                                                    the sample ends with its capture, sum(x) + 0.5 sum(v)
//                                                    + 0.25 sum(y) + 0.125 sum(z) + 0.0625 sum(w)
//
// It models nothing physical. What matters is that mistakes show. Each step sums what every unit of the phase
// before it wrote, and each sample starts from the last one's state, so a unit that never ran, or ran before
// its driver's step was done, changes the bits from there on, and so does a row or a pass unit that ran
// twice. A sum in floating point depends on the order of its additions, so each is taken in one fixed order.
// The number of passes depends on the data, as a solver's iterations do, so no plan can know it beforehand.
// And the job has one of everything a plan can hold: units claimed per phase and per sample, a phase that
// continues another's units, claimed drivers, trailing units and a plain sub-block unit.
//
// Three kinds of mistake leave the bits as they are. A sample unit that runs twice in one phase writes the
// same value again, since it reads nothing that it writes: only its count shows it, one too many, so the
// driver, which waits for the exact number, hangs or takes its next step one unit early. A sample unit's
// second part may run on another participant than its first: it computes the same value there, so the cluster
// counts such cases (scope_violations()). And a missing release or acquire may do no harm on the machine at
// hand: ThreadSanitizer reports it.
//
// Its scale. Shape::scale multiplies the state that a cluster starts from and the step's constant. With one
// near the smallest numbers a double can hold, the clusters compute in the subnormal range, where a thread
// that flushes such numbers to zero gets other bits than one that does not. test_pool.cpp's fp_control test
// shows with it that a worker runs under the caller's floating-point control (the protocol's rule R9).
//
// The executors, and what each leaves out:
//   SpinHarness    its workers look for jobs all the time, between blocks too. Nothing sleeps or wakes, so
//                  when a test fails on it, a lost wake is not the reason
//   LoneExecutor   participant 0 runs alone while the job's cap says more: the job code takes its threaded
//                  path (claims, counts, waits) on one thread, as if every worker were absent. It also
//                  counts the calls of quiesce(), and can note how full an arena was at each
//   KindSwap       hands a job on under another kind, which the job's function must refuse
//
// Not here: the serial twin and the checks that run on all this (job_check.hpp); a pool whose workers sleep
// (test_pool.hpp).
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <span>
#include <thread>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsmtest::job {

// ===========================================================================================================
// SpinHarness: the caller and workers that spin
// ===========================================================================================================

/// The caller and `workers` threads. Each worker spins on the job slots and calls fn for every job
/// whose cap includes it (it may miss jobs published while it was busy: an absent participant). It notes
/// its floating-point control as it starts, and checks after each fn that it has it back (R9's restore).
///
/// The workers look at the slots whether or not a block is open, so begin_block has nobody to wake. The test
/// owns the harness and declares it before the jobs it binds to it: a job's plan quiesces its executor as it
/// is destroyed. begin_block, end_block, run and quiesce come from one thread (rule R11).
class SpinHarness final : public bdsm::rt::Executor {
 public:
  /// What a harness is made with.
  struct Options {
    int workers = 1;                    ///< threads besides the caller
    std::uint64_t last_generation = 0;  ///< JobSlots' start: the first job is the next generation
    void* wait_ctx = nullptr;           ///< passed to every participant's policy
  };

  /// Starts the workers. Each counts as done with generation last_generation, the one the slots start from,
  /// so quiesce() on a harness that has run nothing returns at once.
  explicit SpinHarness(const Options& o)
      : workers_(o.workers), wait_ctx_(o.wait_ctx), slots_(o.last_generation), done_(new Done[o.workers]) {
    // Relaxed: no worker runs yet, and starting a thread orders all that came before it.
    for (int w = 0; w < workers_; ++w) {
      done_[w].generation.store(o.last_generation, std::memory_order_relaxed);
      done_[w].fp_restored.store(true, std::memory_order_relaxed);
    }
    threads_.reserve(static_cast<std::size_t>(workers_));
    for (int w = 0; w < workers_; ++w) threads_.emplace_back([this, w] { loop(w + 1); });
  }
  /// Stops the workers and joins them. One that is inside fn leaves it first.
  ~SpinHarness() {
    stop_.store(true, std::memory_order_release);
    for (std::thread& t : threads_) t.join();
  }
  SpinHarness(const SpinHarness&) = delete;
  SpinHarness& operator=(const SpinHarness&) = delete;

  /// The caller and every worker.
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return workers_ + 1; }
  /// Opens a block: the shared refusals (BlockGate), and nobody to wake.
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t /*block_id*/,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    return gate_.begin(participants, workers_ + 1);
  }
  /// Closes the block; from inside a job it does nothing.
  void end_block() noexcept BDSM_NONBLOCKING override {
    if (!running_) gate_.end();
  }
  /// Refuses as Executor::run documents; else publishes the job to the workers and runs it here as
  /// participant 0. It returns when that call does. A worker may still be inside fn then: quiesce() waits for
  /// it.
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.admit(job, participants, workers_ + 1);
    if (s != bdsm::Status::ok) return s;
    if (running_) return bdsm::Status::not_ready;  // R12
    const std::uint64_t g = slots_.publish(job, participants, wait_ctx_);
    if (g == 0) return bdsm::Status::not_ready;  // the generations are spent
    running_ = true;
    job.fn(bdsm::rt::JobCall{job.ctx, wait_ctx_, g, job.fp_control, 0, participants, job.kind});
    running_ = false;
    return bdsm::Status::ok;
  }
  /// Waits until every worker has finished the latest published job (left fn, or skipped it). The
  /// acquire loads pair with the release each worker makes after fn, so everything a worker did inside fn
  /// happened before this returns (ThreadSanitizer sees the edge). With set_quiesce_waits(false) it returns
  /// at once: a pool whose quiesce does not wait.
  void quiesce() noexcept override {
    if (!quiesce_waits_) return;
    const std::uint64_t target = slots_.generation();
    for (int w = 0; w < workers_; ++w) {
      while (done_[w].generation.load(std::memory_order_acquire) < target) bdsm::rt::cpu_relax();
    }
  }

  /// Whether quiesce() waits (it does by default). The rebinding test turns it off, to show that a debug
  /// build's plan notices a worker that quiesce() left inside fn.
  void set_quiesce_waits(bool waits) noexcept { quiesce_waits_ = waits; }
  /// Jobs worker w (1 .. workers) entered fn for. A count for the test's coverage: read at any time, exact
  /// after quiesce().
  [[nodiscard]] std::uint64_t entered(int w) const noexcept {
    return done_[w - 1].entered.load(std::memory_order_acquire);
  }
  /// Whether worker w's floating-point control was its own again after each fn it ran.
  [[nodiscard]] bool fp_restored(int w) const noexcept {
    return done_[w - 1].fp_restored.load(std::memory_order_acquire);
  }
  /// The harness's state, for a watchdog's report: the latest generation published, and each
  /// worker's last job finished (left fn, or skipped) and jobs entered (relaxed: a diagnostic).
  void dump(std::FILE* f) const {
    std::fprintf(f, "spin harness: %d workers; published %llu\n", workers_,
                 static_cast<unsigned long long>(slots_.generation()));
    for (int w = 0; w < workers_; ++w) {
      std::fprintf(f, "  worker %d: last job finished %llu, jobs entered %llu\n", w + 1,
                   static_cast<unsigned long long>(done_[w].generation.load(std::memory_order_relaxed)),
                   static_cast<unsigned long long>(done_[w].entered.load(std::memory_order_relaxed)));
    }
  }

 private:
  /// What one worker writes and the caller reads, in a cache granule of its own, so that no two workers write
  /// to the same line.
  struct alignas(bdsm::rt::kSharingGranule) Done {
    std::atomic<std::uint64_t> generation{0};  ///< the last job it is done with (left fn, or skipped it)
    std::atomic<std::uint64_t> entered{0};     ///< jobs it entered fn for
    std::atomic<bool> fp_restored{true};  ///< its floating-point control was its own after every fn so far
  };

  /// The thread of worker `participant`: until the destructor, each new job it finds, once.
  void loop(int participant) {
    Done& me = done_[participant - 1];
    std::uint64_t done = me.generation.load(std::memory_order_relaxed);
    // R9 gives a worker its own control state back; the sticky status flags may stay changed. On x86-64 both
    // live in MXCSR, and a unit's arithmetic sets the inexact flag. job.hpp writes the register back, flags
    // included, only if it had to load the caller's control, so a job that needed no write leaves the flag
    // set. So both sides are read without the flags: fp_control_copy(). On arm64 the flags are in FPSR,
    // apart, and the mask is 0.
    const std::uint64_t own_fp = bdsm::rt::fp_control_copy();
    bdsm::rt::PublishedJob d;
    while (!stop_.load(std::memory_order_acquire)) {
      // 1. The latest job, read whole (the slots' sequence lock), if it is newer than the last one. Of
      //    several published while this worker was inside fn it sees the last: it was absent from the others.
      if (slots_.read(d) && d.generation > done) {
        // 2. The cap decides whether it takes part. (A published job has a function: run() refuses one
        //    without.)
        if (participant < d.participants && d.fn != nullptr) {
          // Its own count: nobody else writes it, so a load and a store do.
          me.entered.store(me.entered.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
          d.fn(d.call(participant));
          if (bdsm::rt::fp_control_copy() != own_fp) me.fp_restored.store(false, std::memory_order_relaxed);
        }
        // 3. Done with it. Release, for quiesce(): whoever acquires this value sees all this worker did in
        //    fn, and may then free what fn reads.
        done = d.generation;
        me.generation.store(done, std::memory_order_release);
      } else {
        bdsm::rt::cpu_relax();
      }
    }
  }

  const int workers_;                 ///< Options::workers
  void* const wait_ctx_;              ///< Options::wait_ctx
  bdsm::rt::JobSlots slots_;          ///< the latest job's descriptor: run() publishes, the workers read
  bdsm::rt::BlockGate gate_;          ///< the refusals every executor makes; the caller's alone
  std::unique_ptr<Done[]> done_;      ///< worker w's record at [w - 1]
  std::vector<std::thread> threads_;  ///< the workers
  std::atomic<bool> stop_{false};     ///< the destructor's: the workers leave their loops
  bool running_ = false;              ///< inside run()'s own call of fn (rule R12); the caller's alone
  bool quiesce_waits_ = true;         ///< set_quiesce_waits()
};

// ===========================================================================================================
// LoneExecutor: many participants, of whom only the caller comes
// ===========================================================================================================

/// An executor of up to `max` participants whose workers never come (all absent, ADR-0003 5.4): run()
/// calls fn on the caller alone, with the job's cap, so the job code takes its threaded path (claims,
/// counts, under SpinWait) on one thread, participant 0 claiming every unit. It refuses as BlockGate
/// does (and R12, from inside a job) and counts its quiesce() calls, so a test can see who quiesces
/// and when; watching an arena, it also records the arena's used bytes at each quiesce(), so a test
/// can see whether a quiesce came before anything was carved from it; and at_quiesce's function, called at
/// each, lets a test read what a call has changed by then. One thread: no worker is ever inside fn, so its
/// quiesce has nothing to wait for.
///
/// It does not count the generations against kMaxGeneration, past which Executor::run refuses: no test gives
/// it that many jobs. Declare it before what is bound to it, which quiesces it as it goes.
class LoneExecutor final : public bdsm::rt::Executor {
 public:
  /// An executor that says it has `max` participants.
  explicit LoneExecutor(int max) noexcept : max_(max) {}
  /// The constructor's `max`, though only the caller ever comes.
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return max_; }
  /// Opens a block: the shared refusals.
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t /*block_id*/,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    return gate_.begin(participants, max_);
  }
  /// Closes the block; from inside a job it does nothing.
  void end_block() noexcept BDSM_NONBLOCKING override {
    if (!running_) gate_.end();
  }
  /// The job as the next generation, on the caller as participant 0 of `participants`.
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.admit(job, participants, max_);
    if (s != bdsm::Status::ok) return s;
    if (running_) return bdsm::Status::not_ready;  // R12
    ++generation_;
    last_participants_ = participants;
    running_ = true;
    job.fn(bdsm::rt::JobCall{job.ctx, nullptr, generation_, job.fp_control, 0, participants, job.kind});
    running_ = false;
    return bdsm::Status::ok;
  }
  /// Records the call: the watched arena's used bytes, then the test's function, then the count.
  void quiesce() noexcept override {
    if (watched_ != nullptr && used_n_ < kUsedRecords) used_[used_n_++] = watched_->used();
    if (at_quiesce_ != nullptr) at_quiesce_(at_quiesce_ctx_);
    ++quiesces_;
  }
  /// quiesce() calls so far.
  [[nodiscard]] int quiesces() const noexcept { return quiesces_; }
  /// Jobs run so far (the last generation).
  [[nodiscard]] std::uint64_t jobs() const noexcept { return generation_; }
  /// The cap the last job came with; 0 before the first.
  [[nodiscard]] int last_participants() const noexcept { return last_participants_; }
  /// From here on, each quiesce() records `arena`'s used bytes (Arena::used()), the first 16 kept;
  /// the records so far are dropped. nullptr: none recorded (the records kept until the next watch).
  void watch(const bdsm::Arena* arena) noexcept {
    watched_ = arena;
    if (arena != nullptr) used_n_ = 0;
  }
  /// From here on, each quiesce() calls fn(ctx); nullptr: nothing.
  void at_quiesce(void (*fn)(void*) noexcept, void* ctx) noexcept {
    at_quiesce_ = fn;
    at_quiesce_ctx_ = ctx;
  }
  /// The quiesce() calls recorded since the last watch(arena).
  [[nodiscard]] int watched_quiesces() const noexcept { return used_n_; }
  /// The watched arena's used bytes at the i-th recorded quiesce() (0 <= i < watched_quiesces()).
  [[nodiscard]] std::size_t used_at_quiesce(int i) const noexcept { return used_[i]; }

 private:
  static constexpr int kUsedRecords = 16;         ///< the quiesce() calls a watch records
  const int max_;                                 ///< max_participants()
  bdsm::rt::BlockGate gate_;                      ///< the refusals every executor makes
  std::uint64_t generation_ = 0;                  ///< the last job's generation
  int last_participants_ = 0;                     ///< last_participants()
  int quiesces_ = 0;                              ///< quiesces()
  bool running_ = false;                          ///< inside run()'s call of fn (rule R12)
  const bdsm::Arena* watched_ = nullptr;          ///< the arena watch() names, or none
  std::size_t used_[kUsedRecords] = {};           ///< its used bytes at each recorded quiesce()
  int used_n_ = 0;                                ///< the quiesce() calls recorded
  void (*at_quiesce_)(void*) noexcept = nullptr;  ///< at_quiesce()'s function, or none
  void* at_quiesce_ctx_ = nullptr;                ///< its argument
};

// ===========================================================================================================
// Jobs of another kind
// ===========================================================================================================
// A job's descriptor says its kind (executor.hpp's JobKind): step, the only one the engine's jobs have, or
// tick, reserved for work due at a control tick. Jobs of both may share a block. test_pool.cpp's "jobs of two
// kinds in one block" runs a TickJob between a plan's jobs, and gives each function a job of the wrong kind.

/// A synthetic job of the reserved kind JobKind::tick (executor.hpp), beside a JobPlan's step jobs on one
/// executor: kUnits units, each claimed once per job by a ticket of the job's generation (sync.hpp's
/// try_claim, as a JobPlan claims) and run on whoever claims it; participant 0 claims what is left, waits
/// for every unit's count and folds their values in unit order. A call of another kind claims nothing,
/// writes nothing of the job's and is counted. run() publishes it; the test reads it once run() has returned.
///
/// One object serves many jobs, one at a time, all on one executor: the claims and the counts are never
/// reset, and an older job's ticket never matches a newer one's.
class TickJob {
 public:
  static constexpr int kUnits = 12;  ///< its units

  /// The job of number `number` (its units' values depend on it) on `ex` with `participants` at most, its
  /// descriptor saying `kind`. Inside a block of ex's.
  bdsm::Status run(bdsm::rt::Executor& ex, int number, int participants,
                   bdsm::rt::JobKind kind = bdsm::rt::JobKind::tick) noexcept BDSM_NONBLOCKING {
    number_ = number;
    return ex.run(bdsm::rt::Job{&TickJob::fn, this, kind, bdsm::rt::fp_control_copy()}, participants);
  }
  /// Unit u's value in job `number`.
  [[nodiscard]] static double value(int number, int u) noexcept BDSM_NONBLOCKING {
    return 1.0 / (3.0 + number) + 0.1 * u;
  }
  /// The fold of job `number`: its units' values added in unit order.
  [[nodiscard]] static double fold(int number) noexcept {
    double s = 0.0;
    for (int u = 0; u < kUnits; ++u) s += value(number, u);
    return s;
  }
  /// The last job's fold.
  [[nodiscard]] double result() const noexcept { return result_; }
  /// How often unit u has run, over every job: once per job, if the claims work.
  [[nodiscard]] std::uint64_t runs(int u) const noexcept { return runs_[static_cast<std::size_t>(u)]; }
  /// Units that workers ran, over every job.
  [[nodiscard]] std::uint64_t by_workers() const noexcept {
    std::uint64_t n = 0;
    for (std::size_t p = 1; p < counts_.size(); ++p) n += counts_[p].count.load(std::memory_order_relaxed);
    return n;
  }
  /// Calls of another kind, on every participant (read after a quiesce: a worker refuses at any time).
  [[nodiscard]] std::uint64_t refused() const noexcept { return refused_.load(std::memory_order_relaxed); }

 private:
  /// The job function (rt::JobFn): the class comment.
  static void fn(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
    TickJob& t = *static_cast<TickJob*>(call.ctx);
    // 1. Not this function's kind: counted, and nothing else touched. (An atomic read-modify-write: several
    //    participants may refuse at once.)
    if (call.kind != bdsm::rt::JobKind::tick) {
      t.refused_.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    // 2. Every participant, workers too, takes the units it can. The whole job has one ticket, so each unit
    //    is claimed once in it. The winner alone writes the unit's value and its count of runs, and
    //    advance()'s release store hands both to participant 0. number_ is read only after a claim: a
    //    straggler, which claims nothing, must not read what the next job is writing (rule R1).
    const bdsm::rt::Ticket ticket = bdsm::rt::make_ticket(call.generation, 0, 0);
    for (std::size_t u = 0; u < static_cast<std::size_t>(kUnits); ++u) {
      if (!bdsm::rt::try_claim(t.claims_[u], ticket)) continue;
      t.values_[u] = value(t.number_, static_cast<int>(u));
      ++t.runs_[u];
      bdsm::rt::advance(t.counts_[static_cast<std::size_t>(call.participant)]);
    }
    if (call.participant != 0) return;
    // 3. Participant 0: every unit is claimed by now, but a worker may still be running its own. Wait until
    //    the counts of all participants add up to the units of every job so far, this one's included: the
    //    counts only grow, so the running total is the target (both wrap at 2^32 together). The acquire
    //    loads pair with the release stores of step 2.
    t.done_ += static_cast<std::uint32_t>(kUnits);
    for (;;) {
      std::uint32_t n = 0;
      for (const bdsm::rt::CountWord& w : t.counts_) n += w.count.load(std::memory_order_acquire);
      if (n == t.done_) break;
      bdsm::rt::cpu_relax();
    }
    // 4. The fold, in unit order whoever ran the units, so its bits are fold()'s.
    t.result_ = 0.0;
    for (const double v : t.values_) t.result_ += v;
  }

  std::array<bdsm::rt::TicketWord, kUnits>
      claims_{};  ///< per unit, its claim (a ticket of the job's generation)
  /// Per participant, the units it has run. For 16 of them: the one test that runs a TickJob goes up to
  /// test_pool.hpp's max_p(), 16 at most. Nothing checks that a job's cap stays within them.
  std::array<bdsm::rt::CountWord, 16> counts_{};
  std::array<double, kUnits> values_{};       ///< the running job's values, each its claimer's
  std::array<std::uint64_t, kUnits> runs_{};  ///< runs()
  std::atomic<std::uint64_t> refused_{0};     ///< refused()
  std::uint32_t done_ = 0;                    ///< units of every job so far (step 3); participant 0's alone
  int number_ = 0;                            ///< the running job's, written before it is published
  double result_ = 0.0;                       ///< result()
};

/// `inner` with the kind of every job it is handed replaced while `as` is set: a descriptor whose kind is
/// not its function's.
class KindSwap final : public bdsm::rt::Executor {
 public:
  /// Around `inner`, which outlives it; no kind replaced.
  explicit KindSwap(bdsm::rt::Executor& inner) noexcept : inner_(inner) {}
  std::optional<bdsm::rt::JobKind> as;  ///< the kind written into each job, if any
  /// The inner executor's.
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override {
    return inner_.max_participants();
  }
  /// The inner executor's.
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t block_id,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    return inner_.begin_block(block_id, participants);
  }
  /// The inner executor's.
  void end_block() noexcept BDSM_NONBLOCKING override { inner_.end_block(); }
  /// The inner executor's run(), with a copy of the job whose kind is `as`, if that is set.
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    bdsm::rt::Job j = job;
    if (as) j.kind = *as;
    return inner_.run(j, participants);
  }
  /// The inner executor's.
  void quiesce() noexcept override { inner_.quiesce(); }

 private:
  bdsm::rt::Executor& inner_;  ///< the executor that runs the jobs
};

// ===========================================================================================================
// HoldWait: a wait policy that can hold a worker
// ===========================================================================================================

/// The hold's controls: armed, a worker's next claim attempt holds there until release; held tells the test
/// it is there. Arm it before the job: the attempt is then the worker's first in it, and it owns no unit yet.
///
/// It serves one hold, for a test that needs a worker still inside fn once the job is over
/// (test_protocol.cpp's "rebinding while a worker is still inside fn is refused in debug builds"). That test
/// also gives `held` to SynthCluster::set_gate, so that participant 0 does not finish the job before the
/// worker is there.
struct HoldControl {
  std::atomic<bool> armed{false};    ///< the test's: hold the next worker that is about to claim
  std::atomic<bool> held{false};     ///< the worker's: it is there
  std::atomic<bool> release{false};  ///< the test's: it may go on
};

/// SpinWait with one hold (wait_ctx: a HoldControl, or null for none).
///
/// The hold's flags are acquire and release pairs, so between the test and the held worker there is more
/// order than the protocol gives. The test pool's hooks (test_pool.hpp's TestHooks) are relaxed, for the
/// tests in which ThreadSanitizer must see the protocol's own order alone.
struct HoldWait {
  static constexpr bool kSerial = false;    ///< any number of participants: the threaded path
  static constexpr bool kRealtime = false;  ///< a hold lasts as long as the test likes
  /// One participant's policy in one job, with the harness's control (SpinHarness::Options::wait_ctx).
  explicit HoldWait(void* wait_ctx) noexcept : ctl_(static_cast<HoldControl*>(wait_ctx)) {}
  /// Where the hold is. Armed before the job, it falls on a worker's first claim attempt, when the worker
  /// owns no unit, so participant 0 can finish the job without it. (Later in a job a worker may hold a
  /// driver, a trailing unit or sample units as it tries another claim: at.holding, which this does not
  /// check.) Never holds participant 0.
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept {
    // The exchange takes the arming, so one worker holds, once, however many are about to claim.
    if (ctl_ != nullptr && at.participant != 0 && ctl_->armed.exchange(false, std::memory_order_acq_rel)) {
      ctl_->held.store(true, std::memory_order_release);
      while (!ctl_->release.load(std::memory_order_acquire)) bdsm::rt::cpu_relax();
    }
    return bdsm::rt::ClaimAdvice::claim;
  }
  /// Nothing, as SpinWait.
  void unit_boundary(const bdsm::rt::SwitchPoint& /*at*/) noexcept {}
  /// Spins until done() holds, as SpinWait.
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& /*at*/, Done&& done, bdsm::rt::Progress& /*progress*/) noexcept {
    while (!done()) bdsm::rt::cpu_relax();
  }
  /// Nothing: a spinning waiter sees the store itself.
  void signal(bdsm::rt::Progress& /*progress*/) noexcept {}
  /// The spin hint.
  void relax() noexcept { bdsm::rt::cpu_relax(); }

 private:
  HoldControl* ctl_;  ///< the test's control, or null: never a hold
};
static_assert(bdsm::rt::WaitPolicy<HoldWait>);

// ===========================================================================================================
// The synthetic job
// ===========================================================================================================

/// One per-sample cluster. Its driver's step: rows (phase 0), the sample-scope table opened (phase 2)
/// and continued (phase 3), then 1-3 passes (phase 1) as its data decide, each followed by a serial
/// reduction, then the capture. Every unit writes only its own entries; the step folds in index
/// order. `overrun`: the step asks for more passes than max_phases_per_sample allows (a fault). The file
/// comment has the equations.
///
/// SynthJob owns it at a fixed address, since a plan keeps pointers to it. During a job several threads use
/// its members, which are plain data: the protocol alone keeps them apart. The driver writes a_ to d_, the
/// passes' counters and ring_; a unit writes its own entries; and each reads what the other wrote only after
/// a release and an acquire on one of the protocol's words. The test reads and changes the cluster between
/// jobs, on participant 0's thread.
class SynthCluster {
 public:
  /// The phase kinds, by which the step names the phase to open (indices into phases_). kRows: every row
  /// unit, claimed for the phase. kPass: one pass over the pass units, claimed for the phase. kOpen: the
  /// sample units' first part, and their claim. kContinue: their second part, each on the participant that
  /// holds it.
  enum Kind : int { kRows = 0, kPass = 1, kOpen = 2, kContinue = 3 };
  static constexpr int kPassUnits = 2;               ///< units of a pass
  static constexpr int kSampleUnits = 3;             ///< units claimed for a whole sample
  static constexpr int kMaxPasses = 3;               ///< the most passes the data ask for
  static constexpr int kMaxPhases = 3 + kMaxPasses;  ///< the plan's bound: rows, open, continue, the passes
  /// The captures kept: one per sample of the longest job, so the driver never writes a sample's capture
  /// where a trailing unit may still read an earlier one's of the same job.
  static constexpr int kRing = bdsm::kControlPeriod;

  /// `scale` multiplies the state it starts from and the step's offset (1: the values as they were; with a
  /// subnormal scale x, a and the captures stay subnormal, and the rest falls to zero, or next to it, within
  /// a few dozen samples). `ran`: per participant, the units and driver samples run (null: not counted).
  explicit SynthCluster(int index, double scale = 1.0, std::int64_t* ran = nullptr)
      : index_(index),
        rows_(4 + index),
        scale_(scale),
        ran_(ran),
        x_(static_cast<std::size_t>(rows_)),
        v_(static_cast<std::size_t>(rows_)),
        who_(static_cast<std::size_t>(rows_ + kPassUnits + 2 * kSampleUnits), -1),
        flushed_(who_.size(), -1),
        opener_(kSampleUnits, -1) {
    // 1. The state at the start. (v[0] is -0, which digest() tells from +0.)
    for (int r = 0; r < rows_; ++r) {
      x_[static_cast<std::size_t>(r)] = (0.25 * (r + 1) + 0.125 * index) * scale;  // exact at scale 1
      v_[static_cast<std::size_t>(r)] = -0.0625 * r * scale;
    }
    // 2. The units: unit u of a table owns row u. A plan checks that the rows of a table's units lie within
    //    the cluster's and are disjoint, and reads them for nothing else. For the row units they are the rows
    //    of x and v; for the pass and the sample units they stand for the entries of w, and of y and z.
    for (int u = 0; u < rows_; ++u)
      row_units_.push_back({static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u + 1)});
    for (int u = 0; u < kPassUnits; ++u)
      pass_units_.push_back({static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u + 1)});
    for (int u = 0; u < kSampleUnits; ++u)
      sample_units_.push_back({static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u + 1)});
    // 3. The tables, each with how long a claim on its units lasts, and the phases that use them. The sample
    //    table has two: one that claims its units, and one that continues them.
    tables_[0] = {bdsm::rt::ClaimScope::phase, row_units_};
    tables_[1] = {bdsm::rt::ClaimScope::phase, pass_units_};
    tables_[2] = {bdsm::rt::ClaimScope::sample, sample_units_};
    phases_[kRows] = {0, &SynthCluster::rows, this, bdsm::rt::PhaseRole::claims};
    phases_[kPass] = {1, &SynthCluster::pass, this, bdsm::rt::PhaseRole::claims};
    phases_[kOpen] = {2, &SynthCluster::open, this, bdsm::rt::PhaseRole::claims};
    phases_[kContinue] = {2, &SynthCluster::cont, this, bdsm::rt::PhaseRole::continues};
  }
  // Not copyable: the spec holds pointers into it.
  SynthCluster(const SynthCluster&) = delete;
  SynthCluster& operator=(const SynthCluster&) = delete;

  /// The cluster as a plan takes it: its step, its rows, its bound on phases, its tables and phases. The
  /// views in it are of this object.
  [[nodiscard]] bdsm::rt::ClusterSpec spec() noexcept {
    return {&SynthCluster::step, this, static_cast<std::uint32_t>(rows_), kMaxPhases, tables_, phases_};
  }
  /// Which cluster of the job it is: 0 is the one participant 0 drives.
  [[nodiscard]] int index() const noexcept { return index_; }
  /// Its rows, 4 + index(): x and v have one entry each per row.
  [[nodiscard]] int rows() const noexcept { return rows_; }
  /// Participant 0's first row unit waits for `gate` (the rebinding test's hold), when set.
  void set_gate(std::atomic<bool>* gate) noexcept { gate_ = gate; }
  /// While set, each sample asks for kMaxPasses + 2 passes, two phases more than the plan's bound. The plan
  /// has the driver run those two alone, the same at every participant count, and reports the fault
  /// (JobPlan::last_fault()). Between jobs, or from the driver's own step (NestedRun).
  void set_overrun(bool overrun) noexcept { overrun_ = overrun; }
  /// Called by the driver's step as each stage starts, before its work, with (sample, stage,
  /// participant): the tests' hook for a call from inside a job (NestedRun). Null: none.
  using StepHook = void (*)(void* ctx, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING;
  /// Sets that hook and its context, between jobs.
  void set_hook(StepHook hook, void* ctx) noexcept {
    hook_ = hook;
    hook_ctx_ = ctx;
  }
  /// An event between jobs (a strike): changes the state the next job starts from.
  void strike(double amount) noexcept { x_[0] += amount; }
  /// Continuing parts run by a participant other than the unit's opener (the sample scope broken). 0 for a
  /// correct protocol: the bits alone would not show it, since either participant computes the same value.
  [[nodiscard]] int scope_violations() const noexcept {
    int v = 0;
    for (const int n : violations_) v += n;
    return v;
  }
  /// The participant that last ran unit u of the row, pass, open and continue phases, in that order.
  [[nodiscard]] const std::vector<int>& who() const noexcept { return who_; }
  /// For the same units: 1 if the participant flushed denormals when it ran the unit, else 0 (R9).
  [[nodiscard]] const std::vector<int>& flushed() const noexcept { return flushed_; }
  /// The capture of sample s of the job (what the trailing unit reads, once the driver has published it).
  [[nodiscard]] double capture(int s) const noexcept { return ring_[s]; }
  /// Coverage, so that a test can tell that the workers took part: samples this cluster's driver ran on a
  /// worker, over every job.
  [[nodiscard]] std::int64_t driven_by_workers() const noexcept { return driven_by_workers_; }
  /// Coverage: sample-scope units a worker opened (and so continued: scope_violations() counts any other),
  /// over every job.
  [[nodiscard]] std::int64_t opened_by_workers() const noexcept {
    std::int64_t n = 0;
    for (const std::int64_t k : opened_by_workers_) n += k;
    return n;
  }

  /// Every double of the state, as bits (signed zeros and NaN payloads count), and the passes asked for so
  /// far, added to `out`. A cluster and its twin give the same list after the same jobs.
  void digest(std::vector<std::uint64_t>& out) const {
    auto put = [&out](double d) { out.push_back(std::bit_cast<std::uint64_t>(d)); };
    for (const double d : x_) put(d);
    for (const double d : v_) put(d);
    for (const double d : w_) put(d);
    for (const double d : y_) put(d);
    for (const double d : z_) put(d);
    put(a_);
    put(b_);
    put(c_);
    put(d_);
    for (const double d : ring_) put(d);
    out.push_back(static_cast<std::uint64_t>(passes_seen_));
  }

 private:
  /// The sum of a[0 .. n), from the first entry to the last. Always in this order: in floating point another
  /// order gives other bits.
  static double fold(const double* a, int n) noexcept {
    double s = 0.0;
    for (int i = 0; i < n; ++i) s += a[i];
    return s;
  }
  /// The driver's step (rt::DriverStepFn): the serial work of `stage` of `sample`, then the kind of the phase
  /// to open, or kSampleEnd. It runs on the driver's participant alone, each time after every unit of the
  /// phase before it is counted, so it reads what those units wrote.
  static int step(void* ctx, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    if (c.hook_ != nullptr) c.hook_(c.hook_ctx_, sample, stage, participant);
    double* x = c.x_.data();
    double* v = c.v_.data();
    switch (stage) {
      case 0:
        if (participant != 0) ++c.driven_by_workers_;
        c.count(participant);
        c.a_ = fold(x, c.rows_) * 1e-3 + 0.1 * c.scale_;
        return kRows;
      case 1:
        c.b_ = fold(v, c.rows_) * 0.5;
        return kOpen;
      case 2:
        c.c_ = fold(c.y_.data(), kSampleUnits) * 0.25;
        return kContinue;
      case 3: {
        c.d_ = fold(c.z_.data(), kSampleUnits) + fold(c.w_.data(), kPassUnits) * 0.125;
        // The number of passes from d's bits: known only here, and the same wherever d is the same.
        const auto bits = std::bit_cast<std::uint64_t>(c.d_);
        c.passes_target_ = c.overrun_ ? kMaxPasses + 2 : 1 + static_cast<int>((bits >> 20) % kMaxPasses);
        c.passes_done_ = 0;
        break;
      }
      default:
        c.d_ = c.d_ * 0.5 + fold(c.w_.data(), kPassUnits) * 1e-2;  // the pass's serial reduction
        break;
    }
    // From stage 3 on: one more pass, or the sample's end.
    if (c.passes_done_ < c.passes_target_) {
      ++c.passes_done_;
      ++c.passes_seen_;
      return kPass;
    }
    // The capture. The plan publishes it (its captured word, a release store) after this step returns, so a
    // trailing unit on another participant may then read it.
    c.ring_[sample] = fold(x, c.rows_) + fold(v, c.rows_) * 0.5 + fold(c.y_.data(), kSampleUnits) * 0.25 +
                      fold(c.z_.data(), kSampleUnits) * 0.125 + fold(c.w_.data(), kPassUnits) * 0.0625;
    return bdsm::rt::kSampleEnd;
  }
  // -- The units' functions (rt::UnitFn): unit u's work, on the participant that claimed it -----------------

  /// kRows: row u of x and v.
  static void rows(void* ctx, std::uint32_t u, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    // The rebinding test's gate: participant 0 waits here, inside the job, until the worker is held.
    if (participant == 0 && c.gate_ != nullptr) {
      while (!c.gate_->load(std::memory_order_acquire)) bdsm::rt::cpu_relax();
    }
    double* x = c.x_.data();
    double* v = c.v_.data();
    x[u] = x[u] * 0.999 + c.a_ * (u + 1) * 1e-3;
    v[u] = v[u] * 0.5 + x[u] * c.a_;
    c.mark(u, participant);
  }
  /// Records unit i of the row, pass, open and continue phases, in that order: who ran it, and whether it
  /// flushed denormals. On the participant that ran it: the entry is the unit's, as its results are.
  void mark(std::size_t i, int participant) noexcept {
    who_.data()[i] = participant;
    flushed_.data()[i] = bdsm::DenormalGuard::active() ? 1 : 0;
    count(participant);
  }
  /// One more unit, or driver sample, run by `participant`. Each participant's element is written on its own
  /// thread only.
  void count(int participant) noexcept {
    if (ran_ != nullptr) ++ran_[participant];
  }
  /// kPass: entry u of w.
  static void pass(void* ctx, std::uint32_t u, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    c.w_[u] = c.w_[u] * 0.75 + c.d_ * (u + 1) * 1e-3;
    c.mark(static_cast<std::size_t>(c.rows_) + u, participant);
  }
  /// kOpen: entry u of y, and who claimed the unit for this sample.
  static void open(void* ctx, std::uint32_t u, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    c.y_[u] = c.b_ * (u + 1) + c.z_[u] * 0.25;
    c.opener_.data()[u] = participant;
    if (participant != 0) ++c.opened_by_workers_[u];
    c.mark(static_cast<std::size_t>(c.rows_ + kPassUnits) + u, participant);
  }
  /// kContinue: entry u of z, on the participant that opened the unit in this sample.
  static void cont(void* ctx, std::uint32_t u, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    c.z_[u] = c.y_[u] * 0.5 + c.c_ * 1e-2 * (u + 1);
    if (c.opener_.data()[u] != participant) ++c.violations_[u];  // per unit: its holder's alone
    c.mark(static_cast<std::size_t>(c.rows_ + kPassUnits + kSampleUnits) + u, participant);
  }

  const int index_;          ///< index()
  const int rows_;           ///< rows()
  const double scale_;       ///< the constructor's scale
  std::int64_t* const ran_;  ///< per participant, the units and driver samples run; SynthJob's, or null
  // -- The state: digest() reads all of it but the running sample's two pass counters -----------------------
  std::vector<double> x_, v_;                     ///< per row: the row units'
  std::array<double, kPassUnits> w_{};            ///< the pass units'
  std::array<double, kSampleUnits> y_{}, z_{};    ///< the sample units': what they open, what they continue
  double a_ = 0.0, b_ = 0.0, c_ = 0.0, d_ = 0.0;  ///< the driver's sums (the file comment's a to d)
  int passes_target_ = 0, passes_done_ = 0;       ///< the sample's passes: how many, and how many opened
  std::int64_t passes_seen_ = 0;                  ///< passes over every job
  std::array<double, kRing> ring_{};              ///< the captures, by the job's sample
  // -- What the job records about itself: written by the participant that ran the unit ----------------------
  std::vector<int> who_;                                        ///< who()
  std::vector<int> flushed_;                                    ///< flushed()
  std::vector<int> opener_;                                     ///< per sample unit, who opened it last
  std::array<int, kSampleUnits> violations_{};                  ///< scope_violations(), per unit
  std::array<std::int64_t, kSampleUnits> opened_by_workers_{};  ///< opened_by_workers(), per unit
  std::int64_t driven_by_workers_ = 0;                          ///< driven_by_workers(); the driver's
  // -- What a test sets -------------------------------------------------------------------------------------
  std::atomic<bool>* gate_ = nullptr;  ///< set_gate()
  bool overrun_ = false;               ///< set_overrun()
  StepHook hook_ = nullptr;            ///< set_hook()'s function
  void* hook_ctx_ = nullptr;           ///< its context
  // -- The spec's tables and phases, which spec() has views of ----------------------------------------------
  std::vector<bdsm::rt::UnitSpec> row_units_, pass_units_, sample_units_;  ///< the tables' units
  bdsm::rt::TableSpec tables_[3];                                          ///< rows, passes, samples
  bdsm::rt::PhaseSpec phases_[4];                                          ///< by Kind
};

/// The job's output, which participant 0 mixes the sub-block units' outputs into in plan order. It is never
/// cleared: every job adds to it, entry i getting the i-th sample of each.
struct Mix {
  std::array<double, bdsm::kControlPeriod> out{};  ///< by the job's sample
};

/// A trailing unit: reads its cluster's captures in sample order. SynthJob owns one per cluster. During a
/// job it belongs to the participant that claimed it, and participant 0 mixes its output once the job's
/// sub-block units are all counted.
struct Trailer {
  const SynthCluster* cluster = nullptr;           ///< whose captures it reads
  Mix* mixed = nullptr;                            ///< where its output is mixed
  double state = 0.0;                              ///< a running value: 0.5 of the last, plus the capture
  std::array<double, bdsm::kControlPeriod> out{};  ///< its output, by the job's sample
  int last_participant = -1;                       ///< who ran it last
  std::int64_t by_workers = 0;                     ///< samples read on a worker
  std::int64_t* ran = nullptr;                     ///< per participant, samples read (SynthJob's counts)
  /// Its part of `sample` (rt::TrailFn), called once the driver has published that sample's capture. The
  /// state carries over, so a sample read early, twice or out of order changes the output from there on.
  static void run(void* ctx, int sample, int participant) noexcept BDSM_NONBLOCKING {
    auto& t = *static_cast<Trailer*>(ctx);
    t.state = t.state * 0.5 + t.cluster->capture(sample);
    t.out[static_cast<std::size_t>(sample)] = t.state;
    t.last_participant = participant;
    if (participant != 0) ++t.by_workers;
    if (t.ran != nullptr) ++t.ran[participant];
  }
  /// Participant 0, at the job's end (rt::SubBlockFn): the unit's output added to the job's.
  static void mix(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& t = *static_cast<Trailer*>(ctx);
    for (int i = 0; i < samples; ++i) {
      t.mixed->out[static_cast<std::size_t>(i)] += t.out[static_cast<std::size_t>(i)];
    }
  }
};

/// A plain sub-block unit: a voice that synchronizes with no other cluster, so whoever claims it steps it
/// through all of the job's samples at once. Owned and mixed as a Trailer is.
struct Voice {
  Mix* mixed = nullptr;  ///< where its output is mixed
  double phase = 0.0;    ///< its state: 0.999 of the last, plus 0.01, at each sample
  std::array<double, bdsm::kControlPeriod> out{};  ///< its output, by the job's sample
  int last_participant = -1;                       ///< who ran it last
  std::int64_t by_workers = 0;                     ///< jobs stepped on a worker
  std::int64_t* ran = nullptr;                     ///< per participant, jobs stepped (SynthJob's counts)
  /// The job's samples (rt::SubBlockFn), on the participant that claimed the unit.
  static void run(void* ctx, int samples, int participant) noexcept BDSM_NONBLOCKING {
    auto& v = *static_cast<Voice*>(ctx);
    for (int i = 0; i < samples; ++i) {
      v.phase = v.phase * 0.999 + 0.01;
      v.out[static_cast<std::size_t>(i)] = v.phase * 0.5;
    }
    v.last_participant = participant;
    if (participant != 0) ++v.by_workers;
    if (v.ran != nullptr) ++v.ran[participant];
  }
  /// Participant 0, at the job's end: half the unit's output added to the job's.
  static void mix(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& v = *static_cast<Voice*>(ctx);
    for (int i = 0; i < samples; ++i) {
      v.mixed->out[static_cast<std::size_t>(i)] += v.out[static_cast<std::size_t>(i)] * 0.5;
    }
  }
};

/// The synthetic job's shape. A job and its twin are built with the same one.
struct Shape {
  int clusters = 3;          ///< 1-3: cluster 0 driven by participant 0, the others by claimed drivers
  bool trailing = true;      ///< a trailing unit per cluster
  bool voice = true;         ///< a plain sub-block unit
  int max_participants = 4;  ///< the plan's bound
  double scale = 1.0;        ///< the clusters' scale (SynthCluster): subnormal for the fp_control test
};

/// The synthetic job and its plan; sub-block units in plan order: per claimable cluster its driver
/// then its trailing unit, then the voice, then cluster 0's trailing unit.
///
/// Use: construct it with a shape, init(), bind<Wait>(executor), then run() inside the executor's blocks. One
/// thread, participant 0's, runs the jobs and, between them, reads and changes what they left; only dump()
/// may come from another (a watchdog's), at any time. Declare it after its executor: destroying the plan
/// quiesces the executor.
class SynthJob {
 public:
  /// Builds the clusters, the units and the spec for `shape`, and an arena of exactly the plan's size. The
  /// plan itself is init()'s.
  explicit SynthJob(const Shape& shape) : shape_(shape) {
    // 1. The clusters and their trailing units, each allocated on its own: the plan keeps their addresses, so
    //    they must not move as these lists grow.
    for (int c = 0; c < shape.clusters; ++c) {
      clusters_.push_back(std::make_unique<SynthCluster>(c, shape.scale, ran_.data()));
    }
    for (int c = 0; c < shape.clusters; ++c) {
      trailers_.push_back(std::make_unique<Trailer>());
      trailers_.back()->cluster = clusters_[static_cast<std::size_t>(c)].get();
      trailers_.back()->mixed = &mixed_;
      trailers_.back()->ran = ran_.data();
    }
    voice_.mixed = &mixed_;
    voice_.ran = ran_.data();
    // 2. The clusters' specs; the first is the main one, which participant 0 drives.
    for (auto& c : clusters_) cluster_specs_.push_back(c->spec());
    // 3. The sub-block units, in plan order. A driver stands before its trailing unit, as a plan requires
    //    (rule R8c): whoever looks for work in this order meets the driver first, so nobody waits for
    //    captures that no one has begun to make. Cluster 0's driver is not among them: participant 0 has it
    //    from the start.
    for (int c = 1; c < shape.clusters; ++c) {
      subblocks_.push_back(
          {bdsm::rt::SubBlockKind::driver, static_cast<std::uint32_t>(c), nullptr, nullptr, nullptr});
      if (shape.trailing) {
        subblocks_.push_back({bdsm::rt::SubBlockKind::trailing, static_cast<std::uint32_t>(c), nullptr,
                              &Trailer::run, trailers_[static_cast<std::size_t>(c)].get(), &Trailer::mix});
      }
    }
    if (shape.voice) {
      subblocks_.push_back({bdsm::rt::SubBlockKind::plain, 0, &Voice::run, nullptr, &voice_, &Voice::mix});
    }
    if (shape.trailing) {
      subblocks_.push_back(
          {bdsm::rt::SubBlockKind::trailing, 0, nullptr, &Trailer::run, trailers_[0].get(), &Trailer::mix});
    }
    // 4. The whole spec, views of the lists above, and memory for one plan of it.
    spec_ = {shape.max_participants, cluster_specs_, subblocks_};
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::rt::JobPlan::required_bytes(spec_));
  }
  // Not copyable: the spec and the plan hold pointers into it.
  SynthJob(const SynthJob&) = delete;
  SynthJob& operator=(const SynthJob&) = delete;

  /// Builds the plan. Once per object: the arena holds one plan.
  bdsm::Status init() { return plan_.init(*arena_, spec_); }
  /// The plan built with the sub-block units in `order`, a permutation of spec().subblocks (the claim
  /// order's checks), instead of the job's own order. The arena fits either: it depends on the counts.
  bdsm::Status init(std::span<const bdsm::rt::SubBlockSpec> order) {
    return plan_.init(*arena_, bdsm::rt::JobSpec{shape_.max_participants, cluster_specs_, order});
  }
  /// Binds the plan to the executor its jobs run on, with the wait policy that executor's participants use.
  /// Again for another executor or policy: the plan quiesces the old one first.
  template <class Wait>
  bdsm::Status bind(bdsm::rt::Executor& e) {
    return plan_.bind<Wait>(e);
  }
  /// One job of n samples at this job's sample time (advanced when the job ran: ok). Nonblocking, as
  /// the plan's run is: a block function (the RealtimeSanitizer check's) calls it.
  bdsm::Status run(int n, int participants) noexcept BDSM_NONBLOCKING {
    const bdsm::Status s = plan_.run(n, participants, sample_time_);
    if (s == bdsm::Status::ok) sample_time_ += static_cast<std::uint64_t>(n);
    return s;
  }
  /// The samples left before the next control tick, 1 to kControlPeriod: the longest job that run() takes now
  /// (rule R10: a job never crosses a tick).
  [[nodiscard]] int left_in_tick() const noexcept {
    return bdsm::kControlPeriod - static_cast<int>(sample_time_ % bdsm::kControlPeriod);
  }

  /// Everything the job has computed, as bits: the clusters' states, the trailing units and the voice with
  /// their outputs, the mix, and the sample time. Two jobs of one shape agree here if and only if all these
  /// agree bit for bit, signed zeros and NaN payloads included. Between jobs.
  [[nodiscard]] std::vector<std::uint64_t> digest() const {
    std::vector<std::uint64_t> out;
    for (const auto& c : clusters_) c->digest(out);
    for (const auto& t : trailers_) {
      out.push_back(std::bit_cast<std::uint64_t>(t->state));
      for (const double d : t->out) out.push_back(std::bit_cast<std::uint64_t>(d));
    }
    out.push_back(std::bit_cast<std::uint64_t>(voice_.phase));
    for (const double d : voice_.out) out.push_back(std::bit_cast<std::uint64_t>(d));
    for (const double d : mixed_.out) out.push_back(std::bit_cast<std::uint64_t>(d));
    out.push_back(sample_time_);
    return out;
  }

  /// The plan itself, for what this class does not wrap (preference maps, last_fault()).
  bdsm::rt::JobPlan& plan() noexcept { return plan_; }
  /// The shape it was built with.
  const Shape& shape() const noexcept { return shape_; }
  /// The spec its plan is built from.
  const bdsm::rt::JobSpec& spec() const noexcept { return spec_; }
  /// Cluster c, 0 .. shape().clusters - 1.
  SynthCluster& cluster(int c) noexcept { return *clusters_[static_cast<std::size_t>(c)]; }
  /// Cluster c's trailing unit (built whether or not the shape puts it in the plan).
  Trailer& trailer(int c) noexcept { return *trailers_[static_cast<std::size_t>(c)]; }
  /// The plain sub-block unit (as trailer(): built in any case).
  Voice& voice() noexcept { return voice_; }
  /// Samples run so far.
  [[nodiscard]] std::uint64_t sample_time() const noexcept { return sample_time_; }
  /// Every cluster's SynthCluster::scope_violations(), added.
  [[nodiscard]] int scope_violations() const noexcept {
    int v = 0;
    for (const auto& c : clusters_) v += c->scope_violations();
    return v;
  }
  /// Units, continuing parts, driver samples, trailing samples and voice jobs participant p has run
  /// (read once its jobs are over: each unit's writes reach participant 0 through its count).
  [[nodiscard]] std::int64_t units_run(int p) const noexcept { return ran_[static_cast<std::size_t>(p)]; }
  /// Sub-block units completed on workers: claimed drivers' samples, trailing samples and voice jobs
  /// (read between jobs). Nonzero: some worker's sub-block count has advanced.
  [[nodiscard]] std::int64_t subblock_work_on_workers() const noexcept {
    std::int64_t n = voice_.by_workers;
    for (const auto& c : clusters_) n += c->driven_by_workers();
    for (const auto& t : trailers_) n += t->by_workers;
    return n;
  }
  /// The plan's protocol words, for a watchdog's report (JobPlanTestAccess::dump).
  void dump(std::FILE* f) const;
  /// Between jobs: every completion count set to `counts` and every sub-block count to `subblock`
  /// (JobPlanTestAccess::seed_counts: the executor quiesced first), to take them across 2^32.
  void seed_counts(std::uint32_t counts, std::uint32_t subblock) noexcept;
  /// Whether participant p's counts have passed 2^32 since seed_counts(counts, subblock): one of its
  /// completion counts below `counts`, or its sub-block count below `subblock` (each only grows, by
  /// far less than 2^32 in a test, so a value below its seed has wrapped).
  [[nodiscard]] bool wrapped(int p, std::uint32_t counts, std::uint32_t subblock) const noexcept;

 private:
  Shape shape_;  ///< shape()
  /// units_run(): element p is written by participant p alone, through the units it runs.
  std::array<std::int64_t, bdsm::rt::JobPlan::kMaxParticipants> ran_{};
  std::vector<std::unique_ptr<SynthCluster>> clusters_;  ///< cluster(c)
  std::vector<std::unique_ptr<Trailer>> trailers_;       ///< trailer(c)
  Voice voice_;                                          ///< voice()
  Mix mixed_;                                            ///< the job's output
  std::vector<bdsm::rt::ClusterSpec> cluster_specs_;     ///< the clusters' specs, in order
  std::vector<bdsm::rt::SubBlockSpec> subblocks_;        ///< the sub-block units, in plan order
  bdsm::rt::JobSpec spec_;                               ///< spec(): views of the two lists above
  std::unique_ptr<bdsm::HeapArena> arena_;               ///< the plan's memory
  /// The plan. After all that its jobs touch, so that it is destroyed first: its destructor waits until no
  /// worker is inside a job, and only then do the parts and the arena go.
  bdsm::rt::JobPlan plan_;
  std::uint64_t sample_time_ = 0;  ///< sample_time()
};

// ===========================================================================================================
// NestedRun: a call to run() from inside a job
// ===========================================================================================================

/// A call to the plan's run() from inside one of its jobs (R12), made by the main cluster's step:
/// armed, it is made once, on participant 0 as stage 0 of sample `at_sample` starts, with `samples`
/// and `participants` at the job's sample time, and what run() returned is recorded. With
/// `clear_overrun`, cluster 0's overrun (a fault in each sample that has it) ends there, just before
/// the call, so a fault recorded before the call must survive it. `call` false makes no call: the
/// twin's side, which ends its overrun at the same sample.
///
/// The rule under test is R12: a job's function never calls run(), and a plan refuses such a call before it
/// writes anything, since the job that is running still reads what run() would write. The test owns the
/// object and sets its fields between jobs; the hook uses them on participant 0's thread, so nothing here
/// is shared.
struct NestedRun {
  bdsm::rt::JobPlan* plan = nullptr;       ///< whose run() is called (attach())
  SynthCluster* main = nullptr;            ///< cluster 0, whose step makes the call (attach())
  const SynthJob* job = nullptr;           ///< whose sample time the call names (attach())
  int at_sample = 1;                       ///< the sample of the running job at whose start it is made
  int samples = 1;                         ///< the call's samples
  int participants = 1;                    ///< the call's cap
  bool armed = false;                      ///< make the call in the next job; cleared as it is made
  bool call = true;                        ///< false: only end the overrun
  bool clear_overrun = false;              ///< end cluster 0's overrun there, just before the call
  int calls = 0;                           ///< calls made so far
  bdsm::Status status = bdsm::Status::ok;  ///< what the last call returned

  /// Points it at job `j` and hooks it into cluster 0's step.
  void attach(SynthJob& j) noexcept {
    plan = &j.plan();
    main = &j.cluster(0);
    job = &j;
    main->set_hook(&NestedRun::hook, this);
  }
  /// SynthCluster's StepHook: the call, once per arming, as the class comment says.
  static void hook(void* ctx, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING {
    auto& n = *static_cast<NestedRun*>(ctx);
    if (!n.armed || participant != 0 || sample != n.at_sample || stage != 0) return;
    n.armed = false;
    if (n.clear_overrun) n.main->set_overrun(false);
    if (!n.call) return;
    ++n.calls;
    n.status = n.plan->run(n.samples, n.participants, n.job->sample_time());
  }
};

}  // namespace bdsmtest::job

// ===========================================================================================================
// The seam job.hpp declares: a plan's protocol words
// ===========================================================================================================

namespace bdsm::rt {

/// Tests' access to a JobPlan's protocol words (job.hpp declares it; defined here, for tests only). JobPlan
/// makes it a friend, so these functions, and no others, reach its private words.
struct JobPlanTestAccess {
  /// Off the audio thread, between jobs: quiesces the bound executor (no worker inside fn), then sets
  /// every (cluster, participant) completion count to `counts` and every participant's sub-block
  /// count to `subblock`. Participant 0 reads them after these stores; a worker, after it has read
  /// the next job's descriptor (JobSlots' release and acquire).
  static void seed_counts(JobPlan& plan, std::uint32_t counts, std::uint32_t subblock) noexcept {
    plan.quiesce();
    // Relaxed: no other thread reads them until the next job is published, and its publication orders them.
    for (CountWord& w : plan.counts_) w.count.store(counts, std::memory_order_relaxed);
    for (CountWord& w : plan.subblock_counts_) w.count.store(subblock, std::memory_order_relaxed);
  }
  /// Participant p's completion count of cluster c (between jobs: every unit's store has been seen).
  [[nodiscard]] static std::uint32_t count(const JobPlan& plan, std::uint32_t c, int p) noexcept {
    return plan.counts_[c * static_cast<std::size_t>(plan.max_participants_) + static_cast<std::size_t>(p)]
        .count.load(std::memory_order_acquire);
  }
  /// Participant p's sub-block count, as count().
  [[nodiscard]] static std::uint32_t subblock_count(const JobPlan& plan, int p) noexcept {
    return plan.subblock_counts_[static_cast<std::size_t>(p)].count.load(std::memory_order_acquire);
  }
  /// How many of the plan's ticket words are not 0, of each kind.
  struct Tickets {
    std::size_t claims = 0;    ///< the units' and the sub-block units' claim words
    std::size_t release = 0;   ///< the clusters' release words
    std::size_t captured = 0;  ///< the clusters' captured words
  };
  /// Counts them (between jobs, or after a bind and before its first job: a worker late to leave the last
  /// job claims nothing, so the words stand still).
  [[nodiscard]] static Tickets tickets(const JobPlan& plan) noexcept {
    const auto used = [](auto words) {
      std::size_t n = 0;
      for (const auto& w : words) n += w.ticket.load(std::memory_order_acquire) != 0 ? 1 : 0;
      return n;
    };
    return {used(plan.claims_), used(plan.release_), used(plan.captured_)};
  }
  /// The protocol's words (relaxed loads: a diagnostic, any time): per cluster its release and
  /// captured tickets as (generation, instance, kind) and its participants' counts; each sub-block
  /// unit's claim ticket; the participants' sub-block counts.
  static void dump(const JobPlan& plan, std::FILE* f) {
    auto ticket = [f](Ticket t) {
      std::fprintf(f, "(%llu, %u, %u)", static_cast<unsigned long long>(ticket_generation(t)),
                   ticket_instance(t), ticket_kind(t));
    };
    const auto bound = static_cast<std::size_t>(plan.max_participants_);
    std::fprintf(f, "job plan: %zu clusters, %zu sub-block units, %zu participants at most\n",
                 plan.clusters_.size(), plan.subblocks_.size(), bound);
    if (plan.release_.empty()) return;  // no words: the plan is not built
    for (std::size_t c = 0; c < plan.clusters_.size(); ++c) {
      std::fprintf(f, "  cluster %zu: release ", c);
      ticket(plan.release_[c].ticket.load(std::memory_order_relaxed));
      std::fprintf(f, ", captured ");
      ticket(plan.captured_[c].ticket.load(std::memory_order_relaxed));
      std::fprintf(f, ", counts");
      for (std::size_t q = 0; q < bound; ++q) {
        std::fprintf(
            f, " %u",
            static_cast<unsigned>(plan.counts_[c * bound + q].count.load(std::memory_order_relaxed)));
      }
      std::fprintf(f, "\n");
    }
    static constexpr const char* kKind[] = {"plain", "driver", "trailing"};
    for (std::size_t j = 0; j < plan.subblocks_.size(); ++j) {
      const auto& sb = plan.subblocks_[j];
      std::fprintf(f, "  sub-block unit %zu (%s, cluster %u): claim ", j,
                   kKind[std::min<std::size_t>(static_cast<std::size_t>(sb.kind), 2)],
                   static_cast<unsigned>(sb.cluster));
      ticket(plan.claims_[plan.units_.size() + j].ticket.load(std::memory_order_relaxed));
      std::fprintf(f, "\n");
    }
    std::fprintf(f, "  sub-block counts");
    for (std::size_t q = 0; q < bound; ++q) {
      std::fprintf(f, " %u",
                   static_cast<unsigned>(plan.subblock_counts_[q].count.load(std::memory_order_relaxed)));
    }
    std::fprintf(f, "\n");
  }
};

}  // namespace bdsm::rt

// SynthJob's three functions that reach the plan's words, declared in the class and defined here, after the
// access they go through.
inline void bdsmtest::job::SynthJob::dump(std::FILE* f) const { bdsm::rt::JobPlanTestAccess::dump(plan_, f); }
inline void bdsmtest::job::SynthJob::seed_counts(std::uint32_t counts, std::uint32_t subblock) noexcept {
  bdsm::rt::JobPlanTestAccess::seed_counts(plan_, counts, subblock);
}
inline bool bdsmtest::job::SynthJob::wrapped(int p, std::uint32_t counts,
                                             std::uint32_t subblock) const noexcept {
  if (bdsm::rt::JobPlanTestAccess::subblock_count(plan_, p) < subblock) return true;
  for (std::size_t c = 0; c < clusters_.size(); ++c) {
    if (bdsm::rt::JobPlanTestAccess::count(plan_, static_cast<std::uint32_t>(c), p) < counts) return true;
  }
  return false;
}
