#pragma once
// -- Tests / T21's candidates: the job path stepping a scene, for Leg A's lockstep -------------------------
// OBJECT:    Leg A's candidates (ADR-0003 7.3 and 7.4; the P3 plan, P3.3, "Level 0, shown (Leg A)"):
//            steppers (driver.hpp's Stepper) that step a T21 scene's samples as jobs of the cluster's
//            job path (cluster_job.hpp) on an executor (the serial executor, an executor whose workers
//            never come, the test pool's threads under each wait policy, the turns pool's in an order
//            drawn from a seed), a job's cap drawn per job and the cluster's preferred owners redrawn
//            at random ticks, with the T21 observer called at the hooks' places, so that run_lockstep
//            compares every sample's records with the serial step's; and the coverage a run reports.
// INVARIANT: a candidate steps exactly the reference's samples with the reference's events: an
//            event between jobs applied before its job, an external effort staged for its sample
//            (the job adds it there), each counted taken or refused as Scene::apply would count it;
//            every sample runs inside a job (a refused job, or a process() call that fell back to the
//            serial step, is the candidate's error, never a silent pass); the observer sees each
//            sample's begin before its host update and its end after the scene's work after it, as
//            the reference's begin and end fall, or, where the scene's outputs trail its cluster
//            (Stepper::defers_outputs), each sample's cluster at its step's end (stepped) and every
//            end after the job's last sample, in order; a candidate allocates nothing per sample.
// ENFORCED:  test: test_t21.cpp (every scene against the reference, at every P, policy, precision,
//            FP mode, segmentation and audit pattern, coverage asserted), test_t21_turns.cpp (the
//            turns), its mutants (scripts/mutants: each must make a run fail); structural (the
//            executor's jobs counted before and after each step_block: one per call, or the candidate
//            stops with its error).
// SEE:       driver.hpp (Stepper, run_lockstep), scene.hpp (the scenes' job seams), records.hpp (what
//            is compared); cluster_job.hpp (run_job, the hooks, the staged inputs, the preferred owners);
//            assemblies/assembly_process.hpp (an assembly's process() through jobs, its observer);
//            test_pool.hpp (the test pool, its policies and seeded controls); turns.hpp (the turns pool).
//
// How a candidate steps a job. run_lockstep hands the reference and then the candidate the same job:
// n samples from position(), all audited or all plain, never across a control tick or an event that
// falls between jobs. The candidate then:
//
//   step                                    why
//   events of the job's samples             between-job events (strikes, pedal, dampers, impedance, a
//                                           retune) at its first sample: apply()'d now, as the
//                                           reference applies them before that sample's step;
//                                           external efforts staged for their sample
//                                           (Cluster::stage_bank_effort and stage_string_effort),
//                                           which the job adds at that sample's start (ADR-0003 4.8)
//   the preferred owners, at a tick         a random permutation and random shares for every table
//                                           and cap (Cluster::set_job_preference): any map gives the
//                                           same bits (2.2), so a wrong one shows as a difference
//   the cap                                 1 .. P, drawn per job (5.2: the cap never changes the
//                                           output)
//   the job                                 a cluster scene: Cluster::run_job<Audit>(n, cap), the
//                                           hooks running the observer's begin (H0), the scene's
//                                           after_step (the catch, the FDN, the mics) and the
//                                           observer's end (H7); an assembly scene: one process()
//                                           call of n samples through its bound executor, its
//                                           observer showing each sample and calling T21's
//
// The observer calls cross into the records (virtual, not annotated nonblocking), from hooks the
// job's driver calls inside BDSM_NONBLOCKING code: the hooks' bodies sit inside the pools' escape
// (BDSM_POOLS_ESCAPE_BEGIN/END, which turns -Wfunction-effects off for them only). The records'
// fill and compare allocate nothing (test_t21_reference.cpp's "filling, comparing and hashing
// allocate nothing"), so RealtimeSanitizer has nothing to report there either.
//
// Who owns what. A candidate owns its executor and its scene; its members are declared so that the
// scene goes first (its cluster's destructor quiesces the executor), then the hooks it was bound
// with, then the executor (a pool joins its workers). Its destructor unbinds first, so that the pool's
// counts it reads into the coverage are settled.
//
// Not here: the reference (driver.hpp's ReferenceStepper) and the comparison (run_lockstep); the
// matrix of runs and what each asserts (test_t21.cpp).

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/pools/park_wait.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "job_fixture.hpp"
#include "t21/driver.hpp"
#include "t21/scene.hpp"
#include "test_pool.hpp"
#include "timed_policies.hpp"
#include "turns.hpp"
#include "watchdog.hpp"

namespace bdsm::t21 {

// ===========================================================================================================
// What a candidate runs on, and what a run covered
// ===========================================================================================================

/// A candidate's executor and wait policy (a report's "policy").
enum class Policy : std::uint8_t {
  serial_sync,    ///< rt::SerialExecutor with SerialSync (the Cortex-M7's): P = 1, every unit in the cap-1
                  ///< map's order
  serial_spin,    ///< rt::SerialExecutor with SpinWait: P = 1, the threaded protocol's claims and counts
  lone,           ///< an executor of P participants whose workers never come (job_fixture.hpp's
                  ///< LoneExecutor), SpinWait: participant 0 claims every unit, in each cap's map
  spin,           ///< the test pool, SpinWait (P at most the cores)
  hooked_spin,    ///< the test pool, the hooked spin policy (switch points recorded, no control on)
  elastic,        ///< the test pool, the hooked spin policy with every seeded control on: workers late,
                  ///< absent, stopped, delayed inside units, a perturbed claim order, the straggler
  park,           ///< the test pool, ParkWait (workers park while they wait: any P)
  hooked_park,    ///< the test pool, ParkWait with the test hooks (parking after 16 checks)
  timed_spin,     ///< the test pool, the real-time pool's TimedSpin (timed_policies.hpp: SpinWait with
                  ///< participant 0's waits timed)
  elastic_timed,  ///< TimedSpin with the test hooks and elastic's controls
  turns,  ///< the turns pool: P threads that run one at a time, in an order drawn from the candidate's
          ///< seed, on however few cores
};
inline constexpr int kPolicies = 11;

[[nodiscard]] constexpr const char* policy_name(Policy p) noexcept {
  switch (p) {
    case Policy::serial_sync:
      return "serial+SerialSync";
    case Policy::serial_spin:
      return "serial+SpinWait";
    case Policy::lone:
      return "lone+SpinWait";
    case Policy::spin:
      return "pool+SpinWait";
    case Policy::hooked_spin:
      return "pool+HookedSpinWait";
    case Policy::elastic:
      return "pool+HookedSpinWait+controls";
    case Policy::park:
      return "pool+ParkWait";
    case Policy::hooked_park:
      return "pool+HookedParkWait";
    case Policy::timed_spin:
      return "pool+TimedSpin";
    case Policy::elastic_timed:
      return "pool+HookedTimedSpin+controls";
    case Policy::turns:
      return "turns";
  }
  return "?";
}

/// Whether a policy runs on several threads: the test pool's, or the turns pool's.
[[nodiscard]] constexpr bool threaded(Policy p) noexcept {
  return p != Policy::serial_sync && p != Policy::serial_spin && p != Policy::lone;
}
/// Whether a policy's waits spin without parking (SpinWait, TimedSpin and their hooked forms): never run
/// above the cores, where a spinning participant can stall the one it waits for.
[[nodiscard]] constexpr bool spins(Policy p) noexcept {
  return p == Policy::spin || p == Policy::hooked_spin || p == Policy::elastic || p == Policy::timed_spin ||
         p == Policy::elastic_timed;
}
/// Whether a policy runs the seeded controls (late, absent and stopped workers, the straggler).
[[nodiscard]] constexpr bool elastic(Policy p) noexcept {
  return p == Policy::elastic || p == Policy::elastic_timed;
}
/// Whether a policy counts the units that each worker runs: the test pool's with its TestHooks, and the
/// turns.
[[nodiscard]] constexpr bool hooked(Policy p) noexcept {
  return p == Policy::hooked_spin || p == Policy::hooked_park || p == Policy::turns || elastic(p);
}

/// A joint candidate's further trailing units (joint.hpp's EchoTrail), one per cluster stepped per sample:
/// none, listed behind every cluster, or listed first, which a plan refuses (rule R8c).
enum class Echo : std::uint8_t { none, behind, first };

/// One candidate: its policy, its participants (P: the executor's maximum, each job's cap drawn in
/// 1 .. P), whether it redraws the preferred owners at random ticks, the seed of its own draws (the
/// caps, the maps, the pool's controls), and for the elastic policies how their workers run beside the
/// caller and how often a worker is held as a straggler.
struct CandidateSpec {
  Policy policy = Policy::serial_sync;
  int participants = 1;
  bool redraw_maps = true;
  std::uint64_t seed = 1;
  bdsmtest::pool::Serialize serialize = bdsmtest::pool::Serialize::none;  ///< the elastic policies' workers
  /// The elastic policies: the straggler's chance per worker and job (below 0: all_controls').
  double straggle = -1.0;
  bool drop_workers = false;  ///< the pools: every worker sits every job out (absent participants)
  /// Hooked policies: sub-block units (bit j: unit j in plan order) a worker holding nothing passes over.
  std::uint64_t pass_over_subblocks = 0;
  Echo echo = Echo::none;  ///< joint candidates: a further trailing unit per cluster stepped per sample
  /// The run's first audited and its first plain job at a cap of every participant, not a drawn one
  /// (JobStepper): for a case that is to have both at each P.
  bool whole_first_jobs = false;
};

/// What a candidate did, summed over the runs that share it (the test asserts coverage from it).
struct JobCoverage {
  std::int64_t jobs = 0;               ///< jobs run (one per step_block)
  std::int64_t samples = 0;            ///< samples stepped through jobs
  std::int64_t audited_jobs = 0;       ///< of the jobs, audited ones
  std::int64_t staged = 0;             ///< external efforts staged in a job's input log
  std::int64_t maps_redrawn = 0;       ///< ticks at which the preferred owners were redrawn
  std::uint32_t caps = 0;              ///< bit c - 1: a job ran with cap c
  int whole_runs = 0;                  ///< runs with an audited and a plain job at a cap of all participants
  std::int64_t worker_jobs = 0;        ///< jobs the pool's workers entered (participants 1 ..)
  std::int64_t worker_units = 0;       ///< units the workers started (hooked policies)
  std::int64_t straggles = 0;          ///< straggler holds (elastic); workers inside at a job's end (turns)
  std::int64_t straggler_units = 0;    ///< units a straggler started after its hold: must stay 0
  std::int64_t lates = 0;              ///< late entries (elastic)
  std::int64_t skips = 0;              ///< jobs a worker sat out (elastic)
  std::int64_t parks = 0;              ///< parks inside jobs (hooked ParkWait)
  std::int64_t deferred_jobs = 0;      ///< jobs whose outputs trailed the cluster (a trailing output unit)
  int threaded_runs = 0;               ///< runs on the pool with P >= 2
  int threaded_runs_with_workers = 0;  ///< of them, runs where a worker entered a job

  /// o's counts added to these (a case sums its runs'), the caps' sets joined.
  void add(const JobCoverage& o) noexcept {
    jobs += o.jobs;
    samples += o.samples;
    audited_jobs += o.audited_jobs;
    staged += o.staged;
    maps_redrawn += o.maps_redrawn;
    caps |= o.caps;
    whole_runs += o.whole_runs;
    worker_jobs += o.worker_jobs;
    worker_units += o.worker_units;
    straggles += o.straggles;
    straggler_units += o.straggler_units;
    lates += o.lates;
    skips += o.skips;
    parks += o.parks;
    deferred_jobs += o.deferred_jobs;
    threaded_runs += o.threaded_runs;
    threaded_runs_with_workers += o.threaded_runs_with_workers;
  }
};

// ===========================================================================================================
// The hooks and the observer a job calls
// ===========================================================================================================

/// A cluster scene's job hooks (Cluster::bind_executor's Hooks; cluster_job.hpp calls them on the
/// participant that drives the cluster: participant 0, or in a joint job whichever claimed it): the
/// observer's begin before the sample (H0, before its host update and clock, as the reference calls it before
/// step()), the scene's work after the sample's step (after_step: the catch, the FDN, the mics) and then the
/// observer's end (H7), as the reference runs them after step(). first is the job's first sample's index in
/// the run (the hooks get the job's sample index).
template <class T>
struct SceneJobHooks {
  Scene<T>* scene = nullptr;   ///< the scene the job steps
  Observer<T>* obs = nullptr;  ///< run_lockstep's observer of the running job
  std::int64_t first = 0;      ///< the running job's first sample in the run

  // The observer's members fill and compare records (virtual, unannotated) and the scene's
  // after_step is virtual: the pools' escape, for these bodies only. They allocate nothing.
  BDSM_POOLS_ESCAPE_BEGIN
  /// H0: sample s's begin, T3's energies on an audited sample.
  template <bool Audit>
  void at_sample_begin(int s) noexcept BDSM_NONBLOCKING {
    obs->begin_sample(first + s, Audit);
  }
  /// After the sample's commit and tick: the scene's own work after its cluster's step.
  template <bool Audit>
  void after_tail(int /*s*/) noexcept BDSM_NONBLOCKING {
    scene->after_step(Audit);
  }
  /// H7: sample s's end, every record.
  template <bool Audit>
  void at_sample_end(int s) noexcept BDSM_NONBLOCKING {
    obs->end_sample(first + s, Audit);
  }
  BDSM_POOLS_ESCAPE_END
};

/// An assembly scene's observer of a process() call (assembly_process.hpp's interface): the T21
/// observer's begin at each sample's begin; at its end the sample shown where Parts reads it (with
/// its doubles before the cast, y) and then the T21 observer's end. first: the call's first sample in
/// the run (process() counts its samples from 0).
template <class T>
struct AssemblyJobObserver {
  Scene<T>* scene = nullptr;   ///< the scene whose assembly the call steps
  Observer<T>* obs = nullptr;  ///< run_lockstep's observer of the running job
  std::int64_t first = 0;      ///< the call's first sample in the run

  // As SceneJobHooks: virtual calls into the scene and the observer, the escape for these bodies.
  BDSM_POOLS_ESCAPE_BEGIN
  /// Sample k's begin (before its step, its host update included), T3's energies if audited.
  void begin_sample(int k, bool audited) noexcept BDSM_NONBLOCKING { obs->begin_sample(first + k, audited); }
  /// Sample k has stepped, its outputs to come (after the job, where they trail the cluster).
  void stepped(int k, bool audited) noexcept BDSM_NONBLOCKING { obs->stepped(first + k, audited); }
  /// Sample k's end: shown where Parts reads it (its doubles y too), then every record.
  void end_sample(int k, bool audited, std::span<const double> y) noexcept BDSM_NONBLOCKING {
    scene->show(k, audited, y);
    obs->end_sample(first + k, audited);
  }
  BDSM_POOLS_ESCAPE_END
};

// ===========================================================================================================
// A scene's events and the preferred owners, as every candidate applies and draws them
// ===========================================================================================================

/// A scene's schedule as a candidate applies it, job by job: the events that fall between jobs taken by the
/// scene (Scene::apply) before the job that starts at their sample, the external efforts handed to the job
/// for theirs; each counted taken or refused, as the reference counts it.
template <class T>
class JobSchedule {
 public:
  /// The schedule of `scene`, its events before sample `first` passed over (applied by whoever stepped the
  /// scene there: skipped, not counted).
  void start(Scene<T>* scene, std::int64_t first = 0) noexcept {
    scene_ = scene;
    const std::span<const Event> ev = scene->events();
    while (next_ < ev.size() && ev[next_].sample < first) ++next_;
  }
  /// The events of the job of n samples from k: false, with `error` set, where the job cannot run with them.
  /// `effort(e, offset)` puts external effort e into the job at its sample `offset` and counts it (count()),
  /// or sets `error`. run_lockstep cuts a job before any other event, so one inside it is an error.
  template <class Effort>
  bool open(std::int64_t k, int n, const char*& error, Effort&& effort) noexcept {
    const std::span<const Event> ev = scene_->events();
    for (; next_ < ev.size() && ev[next_].sample < k + n; ++next_) {
      const Event& e = ev[next_];
      if (inside_jobs(e.kind)) {
        effort(e, static_cast<int>(e.sample - k));
        if (error != nullptr) return false;  // a refused staging: the job would run without it
      } else if (e.sample == k) {
        count(e, scene_->apply(e));
      } else {
        error = "an event between jobs fell inside a job";
        return false;
      }
    }
    return true;
  }
  /// Event e counted, taken or refused.
  void count(const Event& e, bool took) noexcept { ++(took ? taken_ : refused_).n[static_cast<int>(e.kind)]; }
  [[nodiscard]] const EventCounts& taken() const noexcept { return taken_; }
  [[nodiscard]] const EventCounts& refused() const noexcept { return refused_; }

 private:
  Scene<T>* scene_ = nullptr;
  std::size_t next_ = 0;  ///< the next event of the scene's schedule
  EventCounts taken_;     ///< events taken, per kind
  EventCounts refused_;   ///< events refused, per kind
};

/// Stages external effort e of `scene` for sample `offset` of cluster c's next job, if the scene would take
/// it (a cluster scene's targets map onto its cluster's bank and string indices, and its sub-stepped groups'
/// fast clusters', as its apply() maps them; an assembly scene takes none). Whether it did; a refused staging
/// sets `error`.
template <class T>
bool stage_effort(const Scene<T>& scene, Cluster<T>& c, const Event& e, int offset,
                  const char*& error) noexcept {
  if (!scene.takes_effort(e)) return false;
  Status st = Status::invalid_argument;
  switch (e.kind) {
    case EventKind::bank_effort:
      st = c.stage_bank_effort(offset, e.a, e.b, e.value);
      break;
    case EventKind::string_effort:
      st = c.stage_string_effort(offset, e.a, e.b, e.value);
      break;
    case EventKind::fast_bank_effort:
      st = c.stage_fast_bank_effort(fast_group(e.a), offset, fast_index(e.a), e.b, e.value);
      break;
    case EventKind::fast_string_effort:
      st = c.stage_fast_string_effort(fast_group(e.a), offset, fast_index(e.a), e.b, e.value);
      break;
    default:
      break;  // no effort: inside_jobs() sends none here
  }
  if (st == Status::ok) return true;
  error = "staging an effort was refused";
  return false;
}

/// New preferred owners for a cluster's tables: per table a random permutation of its units, per cap random
/// shares. Any map gives the same bits (ADR-0003 2.2), so a wrong one shows as a difference. The scratch is
/// made once, for the largest table and cap; a draw allocates nothing.
class MapDraws {
 public:
  /// Scratch for `plan`'s tables and caps up to p; again for another plan.
  void room_for(const ClusterPlan& plan, int p) {
    std::size_t units = order_.size();
    for (int k = 0; k < kJobTables; ++k)
      units = std::max(units, static_cast<std::size_t>(plan.table_units(static_cast<JobTable>(k))));
    order_.assign(units, 0);
    starts_.assign(static_cast<std::size_t>(p) + 1, 0);
    cuts_.assign(static_cast<std::size_t>(p) + 1, 0);
  }
  /// Draws every table's maps for caps 1 .. `caps` from rng and gives each to `set(table, cap, order,
  /// starts)` (a Status). Why it stopped, or null.
  template <class Set>
  [[nodiscard]] const char* draw(const ClusterPlan& plan, int caps, std::mt19937_64& rng,
                                 Set&& set) noexcept {
    for (int k = 0; k < kJobTables; ++k) {
      const auto table = static_cast<JobTable>(k);
      const auto n = static_cast<std::uint32_t>(plan.table_units(table));
      if (n > order_.size()) return "a table grew beyond the maps' scratch";
      for (std::uint32_t i = 0; i < n; ++i) order_[i] = i;
      for (std::uint32_t i = n; i > 1; --i) std::swap(order_[i - 1], order_[rng() % i]);  // Fisher-Yates
      for (int cap = 1; cap <= caps; ++cap) {
        const auto c = static_cast<std::size_t>(cap);
        for (std::size_t p = 1; p < c; ++p) cuts_[p] = static_cast<std::uint32_t>(rng() % (n + 1));
        std::sort(cuts_.begin() + 1, cuts_.begin() + static_cast<std::ptrdiff_t>(c));
        starts_[0] = 0;
        for (std::size_t p = 1; p < c; ++p) starts_[p] = cuts_[p];
        starts_[c] = n;
        const Status st = set(table, cap, std::span<const std::uint32_t>(order_.data(), n),
                              std::span<const std::uint32_t>(starts_.data(), c + 1));
        if (st != Status::ok) return "new preferred owners were refused";
      }
    }
    return nullptr;
  }

 private:
  std::vector<std::uint32_t> order_, starts_, cuts_;  ///< a permutation, shares, cuts
};

// ===========================================================================================================
// The executors' job counts
// ===========================================================================================================

/// Jobs an executor has run, for the check that every step_block ran exactly one job.
[[nodiscard]] inline std::uint64_t jobs_run(const rt::SerialExecutor& ex) noexcept { return ex.generation(); }
[[nodiscard]] inline std::uint64_t jobs_run(const bdsmtest::job::LoneExecutor& ex) noexcept {
  return ex.jobs();
}
template <class W>
[[nodiscard]] std::uint64_t jobs_run(const bdsmtest::pool::TestPool<W>& ex) noexcept {
  return ex.completed();
}
[[nodiscard]] inline std::uint64_t jobs_run(const bdsmtest::turns::TurnPool& ex) noexcept {
  return ex.generation();
}

/// The counts of a pool's workers 1 .. p - 1 added into cov, once it is quiesced; nothing for an executor
/// without them.
template <class Exec>
void add_pool_counts(const Exec& ex, int p, JobCoverage& cov) noexcept {
  if constexpr (requires { ex.counts(0); }) {
    for (int w = 1; w < p; ++w) {
      const bdsmtest::pool::Counts& c = ex.counts(w);
      cov.worker_jobs += static_cast<std::int64_t>(c.jobs.load(std::memory_order_relaxed));
      cov.worker_units += static_cast<std::int64_t>(c.units.load(std::memory_order_relaxed));
      cov.straggles += static_cast<std::int64_t>(c.straggles.load(std::memory_order_relaxed));
      cov.straggler_units += static_cast<std::int64_t>(c.straggler_units.load(std::memory_order_relaxed));
      cov.lates += static_cast<std::int64_t>(c.lates.load(std::memory_order_relaxed));
      cov.skips += static_cast<std::int64_t>(c.skips.load(std::memory_order_relaxed));
      cov.parks += static_cast<std::int64_t>(c.parks.load(std::memory_order_relaxed));
    }
  }
}
/// The turns pool's.
inline void add_pool_counts(const bdsmtest::turns::TurnPool& ex, int p, JobCoverage& cov) noexcept {
  for (int w = 1; w < p; ++w) {
    cov.worker_jobs += static_cast<std::int64_t>(ex.jobs(w));
    cov.worker_units += static_cast<std::int64_t>(ex.units(w));
  }
  cov.straggles += static_cast<std::int64_t>(ex.stragglers());
  cov.straggler_units += static_cast<std::int64_t>(ex.straggler_units());
}

// ===========================================================================================================
// The candidate
// ===========================================================================================================

/// A scene stepped through the job path on an executor of type Exec with wait policy Wait (the file
/// comment). Built with the scene and the executor; binds at construction (a binding refused is the
/// candidate's error()). Not copyable.
template <class T, class Exec, rt::WaitPolicy Wait>
class JobStepper final : public Stepper<T> {
 public:
  JobStepper(std::unique_ptr<Scene<T>> scene, std::unique_ptr<Exec> executor, const CandidateSpec& spec,
             JobCoverage* coverage)
      : ex_(std::move(executor)),
        spec_(spec),
        coverage_(coverage),
        rng_(spec.seed * 0x2545F4914F6CDD1DULL + 77) {
    scene_ = std::move(scene);
    if (scene_ == nullptr || ex_ == nullptr) {
      error_ = "the scene or the executor could not be built";
      return;
    }
    p_ = ex_->max_participants();
    clusters_ = top_clusters(scene_->parts());
    // 1. What the job steps: a cluster scene's cluster with these hooks, or an assembly through its own.
    cluster_ = scene_->stepped_cluster();
    assembly_ = scene_->assembly();
    Status st = Status::invalid_argument;
    if (cluster_ != nullptr) {
      hooks_.scene = scene_.get();
      st = cluster_->template bind_executor<Wait, SceneJobHooks<T>>(*ex_, &hooks_);
    } else if (assembly_.bridge_key != nullptr) {
      st = assembly_.bridge_key->template bind_executor<Wait>(*ex_);
      cluster_ = &assembly_.bridge_key->cluster();
    } else if (assembly_.chord != nullptr) {
      st = assembly_.chord->template bind_executor<Wait>(*ex_);
      cluster_ = &assembly_.chord->cluster();
    } else if (assembly_.string_key != nullptr) {
      st = assembly_.string_key->template bind_executor<Wait>(*ex_);
      // StringKey shows its cluster const only; the candidate only sets its preferred owners,
      // which change no bit (the object itself is not const).
      cluster_ = const_cast<Cluster<T>*>(&std::as_const(*assembly_.string_key).cluster());
    }
    if (st != Status::ok) {
      error_ = "binding the executor was refused";
      return;
    }
    // 2. The schedule, and the preferred owners' scratch.
    schedule_.start(scene_.get());
    maps_.room_for(cluster_->job_plan(), p_);
    cov_.threaded_runs = threaded(spec_.policy) && p_ >= 2 ? 1 : 0;
  }
  /// Unbinds (which quiesces the executor), then adds the run's coverage, the pool's per-worker counts
  /// included, into the case's.
  ~JobStepper() override {
    // Unbound first: quiesced, so the pool's counts are settled; then the coverage.
    if (cluster_ != nullptr) cluster_->unbind_executor();
    if (ex_ != nullptr) add_pool_counts(*ex_, p_, cov_);
    cov_.whole_runs = whole_[false] && whole_[true] ? 1 : 0;
    if (cov_.threaded_runs > 0 && cov_.worker_jobs > 0) cov_.threaded_runs_with_workers = 1;
    if (coverage_ != nullptr) coverage_->add(cov_);
  }
  JobStepper(const JobStepper&) = delete;
  JobStepper& operator=(const JobStepper&) = delete;

  // Stepper's interface (driver.hpp documents each).
  [[nodiscard]] const char* policy() const noexcept override { return policy_name(spec_.policy); }
  [[nodiscard]] int participants() const noexcept override { return p_; }
  [[nodiscard]] const Scene<T>& scene() const noexcept override { return *scene_; }
  [[nodiscard]] const char* error() const noexcept override { return error_; }
  /// A BridgeKey's outputs trail its cluster (bound above 1); the other scenes' follow each sample.
  [[nodiscard]] bool defers_outputs() const noexcept override {
    return assembly_.bridge_key != nullptr && assembly_.bridge_key->outputs_deferred();
  }
  [[nodiscard]] std::int64_t position() const noexcept override { return k_; }
  /// The longest job from here: kMaxJob samples at most, none past the scene's end or any top-level
  /// cluster's next control tick (a job never crosses one, rule R10); 0 once the candidate has failed.
  [[nodiscard]] int max_job() const noexcept override {
    if (error_ != nullptr) return 0;
    std::int64_t m = std::min<std::int64_t>(kMaxJob, scene_->samples() - k_);
    for (const Cluster<T>* c : clusters_) m = std::min<std::int64_t>(m, samples_to_tick(c->sample_time()));
    return static_cast<int>(std::max<std::int64_t>(m, 0));
  }

  /// The executor's block for the driver's block: every participant may join it (each job's cap is
  /// drawn below that).
  void begin_block(int /*samples*/) noexcept override {
    if (error_ == nullptr && ex_->begin_block(++block_, p_) != Status::ok) error_ = "begin_block was refused";
  }
  void end_block() noexcept override { ex_->end_block(); }

  /// One job of n samples (the file comment's table). Refuses (false, nothing stepped) as Stepper
  /// says; a job the job path refused, or one that did not run as one job, stops the candidate (its
  /// error()), after which every call refuses.
  [[nodiscard]] bool step_block(int n, bool audit, Observer<T>& obs) noexcept override {
    if (error_ != nullptr || n < 1 || n > max_job()) return false;
    // 1. The job's events: those between jobs at its first sample only (run_lockstep cuts a job
    //    before any other), applied; the efforts staged for their sample (a cluster scene's: an
    //    assembly scene takes none, as its apply() takes none).
    const auto effort = [this](const Event& e, int offset) noexcept {
      const bool took =
          scene_->stepped_cluster() != nullptr && stage_effort(*scene_, *cluster_, e, offset, error_);
      cov_.staged += took ? 1 : 0;
      schedule_.count(e, took);
    };
    if (!schedule_.open(k_, n, error_, effort)) return false;
    // 2. At a tick, now and then, new preferred owners for every table and cap.
    if (spec_.redraw_maps && cluster_->sample_time() % kControlPeriod == 0 && rng_() % 3 == 0) {
      if (!redraw_maps()) return false;
    }
    // 3. The job's cap, and the job itself.
    int cap = 1 + static_cast<int>(rng_() % static_cast<std::uint64_t>(p_));
    if (spec_.whole_first_jobs && !whole_[audit]) cap = p_;
    if (cap == p_) whole_[audit] = true;
    const std::uint64_t before = jobs_run(*ex_);
    const bool ran = audit ? run<true>(n, cap, obs) : run<false>(n, cap, obs);
    if (!ran) return false;
    if (jobs_run(*ex_) != before + 1) {
      error_ = "the samples did not run as one job";
      return false;
    }
    if (watchdog_ != nullptr) watchdog_->tick();
    ++cov_.jobs;
    cov_.samples += n;
    cov_.audited_jobs += audit ? 1 : 0;
    cov_.deferred_jobs += defers_outputs() ? 1 : 0;
    cov_.caps |= 1U << static_cast<unsigned>(cap - 1);
    k_ += n;
    return true;
  }
  [[nodiscard]] const EventCounts& taken() const noexcept override { return schedule_.taken(); }
  [[nodiscard]] const EventCounts& refused() const noexcept override { return schedule_.refused(); }

  /// The executor (a test reads its counts, or dumps it).
  [[nodiscard]] Exec& executor() noexcept { return *ex_; }
  /// Guards the candidate's jobs with a watchdog (ticked after each job), which dumps the executor.
  void watch(std::unique_ptr<bdsmtest::Watchdog> wd) noexcept { watchdog_ = std::move(wd); }

 private:
  // The job through the cluster (a cluster scene) or the assembly's process().
  template <bool Audit>
  bool run(int n, int cap, Observer<T>& obs) noexcept {
    if (scene_->stepped_cluster() != nullptr) {
      hooks_.obs = &obs;
      hooks_.first = k_;
      if (cluster_->template run_job<Audit>(n, cap) != Status::ok) {
        error_ = "a job was refused";
        return false;
      }
      if (cluster_->last_job_fault() != Status::ok || cluster_->staged_inputs() != 0) {
        error_ = "a job faulted or left inputs staged";
        return false;
      }
      return true;
    }
    // The call's observer, the other one than the last call's: hooks that kept that one would report this
    // call's samples at its indices, which the driver refuses.
    AssemblyJobObserver<T>& adapter = adapters_[at_adapter_ ^= 1];
    adapter.scene = scene_.get();
    adapter.obs = &obs;
    adapter.first = k_;
    const CallBuffers b = scene_->begin_call();
    Status st = Status::ok;
    if (assembly_.bridge_key != nullptr) {
      BridgeKey<T>& key = *assembly_.bridge_key;
      if (key.set_job_participants(cap) != Status::ok) return fail("the job's cap was refused");
      key.template process<Audit>(b.out0, b.out1, n, b.bridge_telemetry, &adapter);
      st = key.last_job_status();
    } else if (assembly_.chord != nullptr) {
      KeyChord<T>& chord = *assembly_.chord;
      if (chord.set_job_participants(cap) != Status::ok) return fail("the job's cap was refused");
      chord.template process<Audit>(b.out0, n, &adapter);
      st = chord.last_job_status();
    } else {
      StringKey<T>& key = *assembly_.string_key;
      if (key.set_job_participants(cap) != Status::ok) return fail("the job's cap was refused");
      key.template process<Audit>(b.out0, n, b.key_telemetry, &adapter);
      st = key.last_job_status();
    }
    // A refused job makes process() step the rest serially, with the same bits: not the job path. Nor is a
    // job whose phases the protocol refused: it runs their units on the driver, with the same bits too.
    if (st != Status::ok) return fail("a job of the process() call was refused");
    if (cluster_->last_job_fault() != Status::ok) return fail("a job of the process() call faulted");
    return true;
  }
  // The candidate stops with `why` as its error(); false, for the caller's return.
  bool fail(const char* why) noexcept {
    error_ = why;
    return false;
  }

  // New preferred owners for every table and cap (MapDraws).
  bool redraw_maps() noexcept {
    const char* const why =
        maps_.draw(cluster_->job_plan(), std::min(p_, cluster_->participant_bound()), rng_,
                   [this](JobTable table, int cap, std::span<const std::uint32_t> order,
                          std::span<const std::uint32_t> starts) noexcept {
                     return cluster_->set_job_preference(table, cap, order, starts);
                   });
    if (why != nullptr) return fail(why);
    ++cov_.maps_redrawn;
    return true;
  }

  // Declared first, destroyed last: the scene's cluster quiesces it as it goes.
  std::unique_ptr<Exec> ex_;
  SceneJobHooks<T> hooks_;                        ///< a cluster scene's hooks, bound with the cluster
  AssemblyJobObserver<T> adapters_[2];            ///< an assembly scene's observers of its calls, in turn
  std::size_t at_adapter_ = 0;                    ///< the last call's
  std::unique_ptr<bdsmtest::Watchdog> watchdog_;  ///< a pool's watchdog (null for the serial executors)
  std::unique_ptr<Scene<T>> scene_;               // its clusters go before the executor and the hooks
  CandidateSpec spec_;             ///< the policy, P, the seed, the maps' redraw, the elastic options
  JobCoverage* coverage_;          ///< the case's coverage, which the destructor adds to (nullable)
  JobCoverage cov_;                ///< this run's coverage
  std::mt19937_64 rng_;            ///< the candidate's own draws: each job's cap, the maps
  bool whole_[2] = {};             ///< a plain [0], an audited [1] job has run at a cap of p_
  int p_ = 1;                      ///< P: the executor's participants
  std::uint64_t block_ = 0;        ///< the executor's last block id
  Cluster<T>* cluster_ = nullptr;  ///< the bound cluster: the scene's, or its assembly's
  AssemblyRef<T> assembly_;        ///< an assembly scene's assembly (none for a cluster scene)
  std::vector<const Cluster<T>*> clusters_;  ///< the scene's top-level clusters, whose ticks bound a job
  MapDraws maps_;                            ///< the preferred owners' draws
  JobSchedule<T> schedule_;                  ///< the scene's events, job by job
  const char* error_ = nullptr;              ///< why the candidate stopped (null: it has not)
  std::int64_t k_ = 0;                       ///< the next sample to step
};

// ===========================================================================================================
// Building a candidate
// ===========================================================================================================

/// A scene's builder for a candidate or a reference (a library entry's, or a test's that changes the
/// scene it builds).
template <class T>
using SceneFactory = std::function<std::unique_ptr<Scene<T>>()>;

/// Makes the executor of `spec`'s policy and participants and returns make.template operator()<Exec, Wait>(
/// executor), Exec its type and Wait its wait policy: the pools with P - 1 workers, the elastic one with
/// every seeded control on (seeded from spec.seed, with spec's serialization and straggler), the turns pool
/// with an order drawn from it.
template <class R, class Make>
R with_executor(const CandidateSpec& spec, Make&& make) {
  using bdsmtest::pool::TestPool;
  const int p = std::max(spec.participants, 1);
  const auto pool = [&]<class W>(std::type_identity<W>) -> R {
    typename TestPool<W>::Options o;
    o.workers = p - 1;
    if (elastic(spec.policy)) {
      o.controls = bdsmtest::pool::all_controls(spec.seed * 7919 + 3, spec.serialize);
      if (spec.straggle >= 0.0) o.controls.straggle = spec.straggle;
    }
    if (spec.drop_workers) o.controls.skip_job = 1.0;
    o.controls.pass_over_subblocks = spec.pass_over_subblocks;
    return make.template operator()<TestPool<W>, W>(std::make_unique<TestPool<W>>(o));
  };
  switch (spec.policy) {
    case Policy::serial_sync:
      return make.template operator()<rt::SerialExecutor, rt::SerialSync>(
          std::make_unique<rt::SerialExecutor>());
    case Policy::serial_spin:
      return make.template operator()<rt::SerialExecutor, rt::SpinWait>(
          std::make_unique<rt::SerialExecutor>());
    case Policy::lone:
      return make.template operator()<bdsmtest::job::LoneExecutor, rt::SpinWait>(
          std::make_unique<bdsmtest::job::LoneExecutor>(p));
    case Policy::spin:
      return pool(std::type_identity<rt::SpinWait>{});
    case Policy::hooked_spin:
    case Policy::elastic:
      return pool(std::type_identity<bdsmtest::pool::HookedSpinWait>{});
    case Policy::park:
      return pool(std::type_identity<pools::ParkWait<>>{});
    case Policy::hooked_park:
      return pool(std::type_identity<bdsmtest::pool::HookedParkWait>{});
    case Policy::timed_spin:
      return pool(std::type_identity<bdsmtest::pool::PoolTimedSpin>{});
    case Policy::elastic_timed:
      return pool(std::type_identity<bdsmtest::pool::HookedTimedSpin>{});
    case Policy::turns:
      return make.template operator()<bdsmtest::turns::TurnPool, bdsmtest::turns::TurnWait>(
          std::make_unique<bdsmtest::turns::TurnPool>(
              p, std::make_unique<bdsmtest::turns::SeededOrder>(spec.seed * 7919 + 3)));
  }
  return R{};
}

/// An executor that can dump its participants' last switch points: the test pools (a watchdog's report).
template <class Exec>
concept DumpsState = requires(const Exec& e, std::FILE* f) { e.dump(f); };

/// The candidate of a scene the factory builds, its runs' coverage summed into *coverage (nullable), on the
/// executor of `spec` (with_executor); a threaded one is guarded by a watchdog that dumps the pool.
template <class T>
StepperFactory<T> candidate_of(SceneFactory<T> build, CandidateSpec spec, JobCoverage* coverage) {
  return [build = std::move(build), spec, coverage]() -> std::unique_ptr<Stepper<T>> {
    return with_executor<std::unique_ptr<Stepper<T>>>(
        spec, [&]<class Exec, class Wait>(std::unique_ptr<Exec> ex) -> std::unique_ptr<Stepper<T>> {
          auto s = std::make_unique<JobStepper<T, Exec, Wait>>(build(), std::move(ex), spec, coverage);
          if constexpr (DumpsState<Exec>)
            s->watch(std::make_unique<bdsmtest::Watchdog>(
                "T21 Leg A candidate", [p = s.get()](std::FILE* f) { p->executor().dump(f); }));
          return s;
        });
  };
}

/// The candidate of a library entry at a length and seed: the scene built from the seed, as the
/// reference builds it (driver.hpp's reference_of).
template <class T>
StepperFactory<T> candidate_of(const SceneEntry<T>& e, Length length, std::uint64_t seed, CandidateSpec spec,
                               JobCoverage* coverage) {
  return candidate_of<T>([&e, length, seed] { return e.build(length, seed); }, spec, coverage);
}

}  // namespace bdsm::t21
