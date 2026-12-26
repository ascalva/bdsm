#pragma once
// -- Assemblies / process(): an assembly's per-sample work around its cluster's step, through jobs too -----
// OBJECT:    what the assemblies' process() functions share (StringKey, BridgeKey, KeyChord, Piano): the
//            observer a caller may hand process() to see each sample's outputs in double, before their
//            cast to float (NoSampleObserver, the default, sees nothing), and the helpers that call it;
//            and the job path's pieces: the observer behind function pointers (SampleObserverRef) that
//            the jobs' hooks call, the split of a process() call into jobs (run_jobs), what an
//            assembly keeps for its jobs (AssemblyJobs), and the split of its board's passes into units
//            of those jobs that its spec may ask for (BoardRanges).
// INVARIANT: an observer changes no state of the assembly and no bit of its outputs: process() with an
//            observer writes the bits it writes without one, and a sample's output handed to the
//            observer is the double whose cast process() writes, to the bit; a process() call of an
//            assembly bound to an executor gives the bits of the serial call (every output, state,
//            audit, telemetry value and observed double, signed zeros included), at every participant
//            count and arrival order: its jobs run the same per-sample functions, in the same order,
//            around the cluster's job, which gives the bits of the cluster's step (cluster_job.hpp); no
//            job crosses a control tick.
// ENFORCED:  structural (an observer only reads: process() hands it its sample index, its Audit and
//            a view of doubles already computed; with NoSampleObserver every call compiles away; the
//            serial loop and the job hooks call one set of per-sample functions; run_jobs cuts each job
//            at the next tick); test: test_assembly_process.cpp's "KeyChord: the observer sees each
//            output in double, the bits process() casts, and changes nothing" and its StringKey and
//            BridgeKey twins; "the assemblies through jobs give the serial process()'s bits, serial
//            executors", "... with the test pool's threads" (in the tsan label) and "binding an
//            assembly: refusals, unbinding, init(), a call outside a block, the participants";
//            test_cluster_plan.cpp's "an assembly's spec takes its cluster's participant bound and its
//            board's ranges" (BoardRanges); test_multi_cluster.cpp and t21/test_t21_joint.cpp (the
//            assemblies in a job of several clusters).
// SEE:       key_chord.hpp (KeyChord::process), string_key.hpp (StringKey::process), bridge_key.hpp
//            (BridgeKey::process); cluster_job.hpp (the cluster's job and its hooks), multi_cluster_job.hpp
//            (a job of several clusters: join, join_whole, open_job); the P3 plan, P3.3
//            ("the per-sample outputs in double", which T21's records compare: tests/cpp/t21/
//            records.hpp; "the assemblies' process<Audit>(n) splits n into jobs"); ADR-0003 2.1 (Level
//            0: every output and double intermediate bit for bit), 2.4 item 9 (the float cast hides
//            differences, so the doubles are compared), 4.3 (S1: the hooks' places), 4.8 (a job never
//            crosses a tick).
//
// An assembly (a piano key, a chord of keys) owns one cluster (junctions/cluster.hpp) and does its
// own work around each of the cluster's steps: before the step, with Audit, it takes the stored
// energy for its balance; after it, the hammers' catch (the backcheck), the outputs (a board
// velocity, the mics' pressure) and, with Audit, the balance E+ - E = outside work - dissipated. Its
// process(out, n) runs that loop n times. The work around the step is written as functions that
// process() calls, so that the cluster's job hooks run the same work in the same order (below).
//
// Why an observer. process() writes its outputs as float. Level 0 compares every output and every
// double intermediate bit for bit (ADR-0003 2.1), and a cast to float hides most differences in the
// double it rounds: over 4,800 samples it hid every one (ADR-0003 2.4 item 9). So process() takes an
// optional observer, a template parameter, and hands it each sample's outputs in double, before the
// cast. The default, NoSampleObserver, does nothing, and its calls compile away: process() without an
// observer is the same code as before the observer existed. An observer's member functions must be
// nonblocking (BDSM_NONBLOCKING), since process() is, and must not call into the assembly.
//
// An observer's interface (NoSampleObserver shows it):
//
//   call                           when                                         sees
//   begin_sample(k, audited)       sample k of the call, before the cluster's   the cluster's state
//                                  step (and after the energy an audited          before the sample
//                                  sample's balance takes)
//   stepped(k, audited)            after sample k's step and catch, before its   the cluster's state
//                                  outputs; optional: an observer without it     after the sample
//                                  is not called there
//   end_sample(k, audited, y)      after sample k's step, catch, outputs and     y: the sample's outputs
//                                  balance (and telemetry)                       in double, before the cast
//
// The three come in this order for each sample, sample by sample, except where an assembly's outputs
// trail its cluster (BridgeKey's trailing output unit, through jobs): there every end_sample of a job
// comes after the job's last sample has stepped, still in sample order, so that only stepped() finds the
// cluster as its own sample left it (BridgeKey::outputs_deferred()); and until then the output side (the
// FDN, the bridge's high-pass and mics' carry) belongs to the unit, so that begin_sample and stepped must
// not read it. (The balance is made after the job, each sample's just before its end_sample.) All of them
// come on the thread that calls process(). k counts the call's samples from 0 (out[k] is sample k's
// output); `audited` is process()'s Audit.
// What y holds is each assembly's: KeyChord's and StringKey's one output channel; BridgeKey's two
// channels, then the output path's double intermediates (BridgeKey::ObservedValue).
//
// Through jobs (the P3 plan, P3.3). An assembly's bind_executor<Wait>(executor) binds its cluster
// (Cluster::bind_executor) with the assembly's job hooks: process() then runs its samples as the
// cluster's jobs (Cluster::run_job), and the hooks run the assembly's per-sample work at the places
// the serial loop runs it around step():
//
//   hook (cluster_job.hpp)   serial process()                    the assemblies' functions
//   at_sample_begin          before step(): the audit's energy   sample_energy; the observer's begin
//   after_tail               after step(): the FDN, the catch    drive_tail (BridgeKey); catch_hammers
//   at_sample_end            the outputs, balance, telemetry     the observer's stepped; end_sample (with
//                                                                its end)
//
// A BridgeKey whose participant bound is above 1 shares its output work out instead (its trailing output
// unit: bridge_key.hpp): at_sample_end captures what the outputs read, the unit makes them behind the
// driver, and the balance and the observer's ends follow the job, with the same bits.
//
// The hooks run on participant 0, the caller, after the cluster's whole sample (the commit of the
// sub-stepped keys and the sleep tick included: the catch reads the contacts' compressions the commit
// rewrites) and before the next sample's host updates (a tick's update may book parametric work, which
// the balance's energy before must not include). So a job's samples give the bits of the serial
// process()'s, and the observer sees the same values in the same order. run_jobs splits the call's n
// samples as the facade will: each job from the cluster's sample_time() to the next control tick at
// most (a job never crosses one: Cluster::run_job refuses it), or to the call's end; each job's
// samples are all audited or all plain, as the call's. The caller opens the executor's block around
// process(), as for any job (Executor::begin_block): a job refused (outside a block, say) runs
// nothing, and process() steps the call's remaining samples serially, with the same bits, keeping
// the refusal for last_job_status(). Unbound, process() is the serial loop.
//
// In a job of several clusters (multi_cluster_job.hpp; ADR-0003 5.2's amendment of 2026-12-14). An assembly
// can share one executor's job with other clusters in either of its two kinds:
//
//   call                         what the job then runs                     before each job, the caller
//   join(job)                    the assembly's cluster per sample, with    open_job(buffers, telemetry,
//                                the hooks above around each sample (and    observer), whose index 0 is the
//                                BridgeKey's trailing unit)                 job's first sample
//   join_whole(job, unit)        the caller's unit, whole, on one           whatever its unit reads: its
//                                participant: its run<Audit>(n) is the      run calls process<Audit> with
//                                assembly's serial process() of n samples   the caller's buffers
//
// From join to the first open_job the samples are stepped and go nowhere: the buffers of an earlier
// process() call are forgotten. Each declares to the job what the assembly holds beside its cluster
// (BridgeKey: its bridge and its FDN tail; KeyChord: its bridge), so that a job of two clusters that share
// one is refused. In such a job process() is not the way in: the job's own run_job advances every member at
// once (called between two jobs, process() steps the assembly alone, serially). The bits are the serial
// process()'s either way; the hooks and the observer then run on the participant that drives the cluster:
// the caller for the job's first member, for any other whichever claimed it, the caller too where no worker
// came (a BridgeKey's outputs that trail on whoever claimed their unit, and its observer's end_sample on the
// caller, after the job). init(), unbind_executor() and the assembly's end take its cluster out, which
// dissolves the job.
//
// Not here: the outputs themselves and their order (each assembly's file); the cluster's job and its
// hooks' contract (cluster_job.hpp); a job of several clusters (multi_cluster_job.hpp); who opens the blocks
// (the front ends, P6; the tests and the firmware smoke open their own).

#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsm {

// ===========================================================================================================
// The observer
// ===========================================================================================================

/// The default observer of an assembly's process(): it sees nothing, and process() skips every call
/// to it at compile time (observing). Its members show the interface an observer has (the file
/// comment); stateless.
struct NoSampleObserver {
  /// Before sample k's step: nothing.
  void begin_sample(int /*k*/, bool /*audited*/) noexcept BDSM_NONBLOCKING {}
  /// After sample k's step and catch, before its outputs (optional): nothing.
  void stepped(int /*k*/, bool /*audited*/) noexcept BDSM_NONBLOCKING {}
  /// After sample k, with its outputs y in double before their cast: nothing.
  void end_sample(int /*k*/, bool /*audited*/, std::span<const double> /*y*/) noexcept BDSM_NONBLOCKING {}
};

/// Whether process() hands obs anything: false for NoSampleObserver (at compile time) and for a null
/// pointer, else true. process() computes an output it does not write only when observed.
template <class Observer>
[[nodiscard]] constexpr bool observing(const Observer* obs) noexcept BDSM_NONBLOCKING {
  if constexpr (std::is_same_v<Observer, NoSampleObserver>) {
    return false;
  } else {
    return obs != nullptr;
  }
}

/// obs->begin_sample(k, audited), when observing(obs).
template <class Observer>
void observe_begin(Observer* obs, int k, bool audited) noexcept BDSM_NONBLOCKING {
  if (observing(obs)) obs->begin_sample(k, audited);
}

/// Whether an observer has the optional stepped(k, audited), noexcept.
template <class Observer>
concept ObservesSteps = requires(Observer& o, int k, bool audited) {
  { o.stepped(k, audited) } noexcept;
};
/// The optional member's name, for NamesSteps to look up beside an observer's own.
struct StepsName {
  int stepped;  ///< the name stepped
};
/// An observer's members and StepsName's in one class, which nothing makes an object of: a name both have is
/// ambiguous here, whatever the observer, const or not, calls by it.
template <class Observer>
struct ObserverBesideStepsName : std::remove_cv_t<Observer>, StepsName {
 protected:
  ~ObserverBesideStepsName();  ///< declared alone, never defined (as job_plan.hpp's HooksBesideTrailNames)
};
/// An observer with a member named stepped: in any form where NamesCanBeSeen (job_plan.hpp), else one that
/// can be called as ObservesSteps calls it.
template <class Observer>
concept NamesSteps = requires(Observer& o, int k, bool audited) { o.stepped(k, audited); } ||
                     (NamesCanBeSeen<Observer> && !requires { &ObserverBesideStepsName<Observer>::stepped; });
/// An observer that names no stepped, or has one as ObservesSteps has it. Another (one that may throw, or
/// that takes something else than the sample and its Audit) would never be called: process() refuses it at
/// compile time, as far as NamesSteps sees it.
template <class Observer>
concept StepsAsDocumented = ObservesSteps<Observer> || !NamesSteps<Observer>;

/// obs->stepped(k, audited), when observing(obs) an observer that has it.
template <class Observer>
void observe_stepped(Observer* obs, int k, bool audited) noexcept BDSM_NONBLOCKING {
  static_assert(StepsAsDocumented<Observer>, "an observer's stepped is stepped(int, bool) noexcept");
  if constexpr (ObservesSteps<Observer>) {
    if (observing(obs)) obs->stepped(k, audited);
  }
}

/// An observer behind function pointers: what an assembly's job hooks call. The hooks' type is
/// fixed when the executor is bound (Cluster::bind_executor takes it), and an observer's type is each
/// process() call's, so the call hands its observer to the hooks through this. Empty (of(nullptr) or
/// of a NoSampleObserver): observing() is false and nothing is called. Holds a pointer, valid for the
/// process() call that made it; real-time safe.
class SampleObserverRef {
 public:
  /// begin_sample's and stepped's pointer type: (observer, k, audited).
  using BeginFn = void (*)(void* obs, int k, bool audited) noexcept BDSM_NONBLOCKING;
  /// end_sample's pointer type: (observer, k, audited, y).
  using EndFn = void (*)(void* obs, int k, bool audited, std::span<const double> y) noexcept BDSM_NONBLOCKING;

  /// The reference to obs (an observer that observing() calls, else an empty one).
  template <class Observer>
  [[nodiscard]] static SampleObserverRef of(Observer* obs) noexcept BDSM_NONBLOCKING {
    static_assert(StepsAsDocumented<Observer>, "an observer's stepped is stepped(int, bool) noexcept");
    SampleObserverRef r;
    if (observing(obs)) {
      r.obs_ = static_cast<void*>(obs);
      r.begin_ = &begin_thunk<Observer>;
      if constexpr (ObservesSteps<Observer>) r.stepped_ = &stepped_thunk<Observer>;
      r.end_ = &end_thunk<Observer>;
    }
    return r;
  }
  /// The observer's begin_sample, if any.
  void begin_sample(int k, bool audited) const noexcept BDSM_NONBLOCKING {
    if (begin_ != nullptr) begin_(obs_, k, audited);
  }
  /// The observer's stepped, if it has one.
  void stepped(int k, bool audited) const noexcept BDSM_NONBLOCKING {
    if (stepped_ != nullptr) stepped_(obs_, k, audited);
  }
  /// The observer's end_sample, if any.
  void end_sample(int k, bool audited, std::span<const double> y) const noexcept BDSM_NONBLOCKING {
    if (end_ != nullptr) end_(obs_, k, audited, y);
  }
  /// It refers to an observer.
  [[nodiscard]] bool active() const noexcept BDSM_NONBLOCKING { return end_ != nullptr; }

 private:
  template <class Observer>
  static void begin_thunk(void* obs, int k, bool audited) noexcept BDSM_NONBLOCKING {
    static_cast<Observer*>(obs)->begin_sample(k, audited);
  }
  template <class Observer>
  static void stepped_thunk(void* obs, int k, bool audited) noexcept BDSM_NONBLOCKING {
    static_cast<Observer*>(obs)->stepped(k, audited);
  }
  template <class Observer>
  static void end_thunk(void* obs, int k, bool audited, std::span<const double> y) noexcept BDSM_NONBLOCKING {
    static_cast<Observer*>(obs)->end_sample(k, audited, y);
  }

  void* obs_ = nullptr;        ///< the observer, or null
  BeginFn begin_ = nullptr;    ///< its begin_sample, or null
  BeginFn stepped_ = nullptr;  ///< its stepped, or null (it has none)
  EndFn end_ = nullptr;        ///< its end_sample, or null
};

/// observing() of a reference: whether it refers to an observer (a non-template overload, so it is
/// chosen over the template for a SampleObserverRef).
[[nodiscard]] inline bool observing(const SampleObserverRef* r) noexcept BDSM_NONBLOCKING {
  return r != nullptr && r->active();
}

// ===========================================================================================================
// Through jobs
// ===========================================================================================================

/// The samples a job may run from a cluster's clock sample_time: up to the next control tick (the
/// next multiple of kControlPeriod; a job starting on one runs kControlPeriod), as Cluster::run_job
/// checks it (rt::JobPlan::run's R10, which reads a negative clock as an unsigned one: 2^64 is a
/// multiple of kControlPeriod, so its place in the period is kept).
[[nodiscard]] constexpr int samples_to_tick(std::int64_t sample_time) noexcept BDSM_NONBLOCKING {
  return kControlPeriod - static_cast<int>(static_cast<std::uint64_t>(sample_time) % kControlPeriod);
}

/// The split of an assembly's board in its cluster's jobs, asked in its spec (Cluster::set_bank_ranges;
/// ADR-0003 4.3's L0; job_plan.hpp's "A split bank"): at most `modes` mode ranges and `ports` port ranges
/// (the plan clamps each to the board's own), units that a job's participants share. 1 and 1, the default:
/// the board's passes whole. It changes no bit, only how the work can be shared; a board of four ports or
/// fewer (two segments: off the generic path) stays whole whatever is asked, and a cluster with no job path
/// (a participant bound of 0) ignores it. Plain data.
struct BoardRanges {
  /// The most of each a spec may ask for: a sanity limit, four for each of the most participants.
  static constexpr int kMax = 4 * rt::JobPlan::kMaxParticipants;
  int modes = 1;  ///< mode ranges at most, 1 .. kMax
  int ports = 1;  ///< port ranges at most, 1 .. kMax

  /// Both counts within 1 .. kMax.
  [[nodiscard]] constexpr bool valid() const noexcept {
    return modes >= 1 && modes <= kMax && ports >= 1 && ports <= kMax;
  }
  /// No split is asked.
  [[nodiscard]] constexpr bool whole() const noexcept { return modes == 1 && ports == 1; }
};

/// Gives capacity `cap` (a Cluster<T>::Capacity, its max_participants set) the room for just `r`'s ranges:
/// none for a whole board or without a job path. Plan time.
template <class Capacity>
constexpr void add_range_room(Capacity& cap, const BoardRanges& r) noexcept {
  if (cap.max_participants < 1 || r.whole()) return;
  cap.mode_ranges = r.modes;
  cap.port_ranges = r.ports;
}

/// Asks cluster c (carved with add_range_room) to split its bank `bank`, the board, as `r` says: ok, also
/// where there is nothing to ask (a whole board, no job path); else set_bank_ranges' status. Before the
/// cluster's prepare(), which makes the ranges. Plan time.
template <class C>
Status ask_board_ranges(C& c, int bank, const BoardRanges& r) noexcept {
  if (c.participant_bound() < 1 || r.whole()) return Status::ok;
  return c.set_bank_ranges(bank, r.modes, r.ports);
}

/// One row of `size` values of type U for every sample a job may have: where the thread that steps an
/// assembly leaves what its trailing output unit reads of a sample behind it (job_plan.hpp, "The trailing
/// output unit"). The rows are padded so that no two share a sharing granule wherever the arena's block
/// starts in one: one thread fills a row while another reads the last. Views of the arena it was carved from;
/// nothing in it before init().
template <class U>
struct JobRows {
  std::span<U> values;     ///< [kControlPeriod][stride]
  std::size_t stride = 0;  ///< from one row to the next, in values of U
  std::size_t size = 0;    ///< a row's values

  /// The stride of rows of n values: whole granules past the row's end, wherever the row starts in one.
  [[nodiscard]] static constexpr std::size_t stride_for(std::size_t n) noexcept {
    const std::size_t bytes = n * sizeof(U) + Arena::kAlign;
    return (bytes + rt::kSharingGranule - 1) / rt::kSharingGranule * (rt::kSharingGranule / sizeof(U));
  }
  /// The arena bytes init() takes for rows of n values.
  [[nodiscard]] static constexpr std::size_t bytes_for(std::size_t n) noexcept {
    return Arena::bytes_for<U>(static_cast<std::size_t>(kControlPeriod) * stride_for(n));
  }
  /// Carve the rows. Plan time; Arena::failed() tells an arena too small.
  void init(Arena& arena, std::size_t n) noexcept {
    size = n;
    stride = stride_for(n);
    values = arena.alloc<U>(static_cast<std::size_t>(kControlPeriod) * stride);
  }
  /// Sample s's row, 0 <= s < kControlPeriod.
  [[nodiscard]] std::span<U> row(int s) const noexcept BDSM_NONBLOCKING {
    return {values.data() + static_cast<std::size_t>(s) * stride, size};
  }
};

/// What an assembly keeps for its jobs (bind_assembly fills it): each job's participant cap, the most
/// it may be, and the last refusal.
struct AssemblyJobs {
  int participants = 1;  ///< each job's cap (set_job_participants), 1 .. max
  int max = 1;           ///< the bound executor's max_participants()
  /// The last run_jobs(): ok, or its refused job's status. Where a process() call makes several (the piano's,
  /// one for each stretch between two events), the assembly keeps the call's.
  Status status = Status::ok;
};

/// Binds `cluster` (an assembly's) to `executor` with wait policy Wait and the assembly's `hooks`
/// (Cluster::bind_executor, which refuses as it documents, changing nothing), and on success sets
/// `jobs` for it: a cap of the executor's max_participants(), no refusal. Off the audio thread.
template <rt::WaitPolicy Wait, class C, class Hooks>
Status bind_assembly(C& cluster, rt::Executor& executor, Hooks* hooks, AssemblyJobs& jobs) noexcept {
  const Status st = cluster.template bind_executor<Wait, Hooks>(executor, hooks);
  if (st == Status::ok) {
    jobs.max = executor.max_participants();
    jobs.participants = jobs.max;
    jobs.status = Status::ok;
  }
  return st;
}

/// Sets each job's participant cap to p: ok; invalid_argument outside 1 .. jobs.max (unchanged);
/// not_ready if `bound` is false (no executor: nothing to cap). Between process() calls; real-time
/// safe.
[[nodiscard]] inline Status set_assembly_participants(AssemblyJobs& jobs, bool bound,
                                                      int p) noexcept BDSM_NONBLOCKING {
  if (!bound) return Status::not_ready;
  if (p < 1 || p > jobs.max) return Status::invalid_argument;
  jobs.participants = p;
  return Status::ok;
}

/// Runs the first samples of an assembly's process() call of n samples as jobs of its bound cluster c
/// (the file comment): each job from c.sample_time() to the next control tick or the call's end, with
/// at most jobs.participants participants, after setting hooks.base to the call's index of the job's
/// first sample (the hooks add it to the job's sample index). Returns the samples that ran: n, or
/// fewer when a job was refused (it ran nothing), whose status goes to jobs.status (ok otherwise); the
/// caller steps the rest serially. On the audio thread, inside the executor's block; real-time safe.
template <bool Audit, class C, class Hooks>
int run_jobs(C& c, Hooks& hooks, int n, AssemblyJobs& jobs) noexcept BDSM_NONBLOCKING {
  jobs.status = Status::ok;
  int s = 0;
  while (s < n) {
    // 1. Up to the next tick, where the host updates land: a job never crosses one (rule R10).
    const int left = samples_to_tick(c.sample_time());
    const int len = n - s < left ? n - s : left;
    // 2. The hooks index the call's outputs and telemetry from the job's first sample.
    hooks.base = s;
    const Status st = c.template run_job<Audit>(len, jobs.participants);
    if (st != Status::ok) {
      jobs.status = st;  // nothing ran: the caller steps samples s .. n - 1 serially
      break;
    }
    s += len;
  }
  return s;
}

}  // namespace bdsm
