#pragma once
// -- Junctions / Cluster's job path: one cluster's samples run as a job on an executor's participants
// -------- OBJECT:    the definitions of Cluster's job path (ADR-0003 4, 5; the P3 plan, P3.3), included at
// the
//            end of cluster.hpp: binding an executor (bind_executor, unbind_executor, quiesce), a job
//            of up to one control period's samples on it (run_job), the job's driver and its units
//            as the job protocol (rt/job.hpp) calls them, and the plan's build at prepare()
//            (build_job_plan) with its preferred owners and the one-part-one-use check.
// INVARIANT: a job's samples give the bits of as many calls of step<Audit>() with the hooks around
//            each, at every participant count, cap and arrival order; a job never crosses a control
//            tick; no worker is inside a job function while the plan, the protocol's words or the
//            cluster's memory change (a bound cluster's init(), prepare() and destructor, and its
//            assembly's init() and destructor, quiesce the executor first); a bound cluster steps no
//            part twice; the job functions are nonblocking (PM_NONBLOCKING) and allocate nothing.
// ENFORCED:  structural (the driver runs the serial step on participant 0; the units of a phase own
//            disjoint rows); test: test_cluster_plan.cpp's "bind_executor refuses as documented,
//            changing nothing", "a bound cluster refuses a topology that uses a part twice; the
//            serial step keeps accepting it", "who quiesces: init(), prepare() and the destructor of
//            a bound cluster", "an assembly's init() and destructor quiesce its cluster's executor",
//            "a job gives the serial step's bits at every participant count and audit pattern" and,
//            with the test pool's threads (in the tsan label), "prepare, init and destruction of a
//            bound cluster with every worker held as a straggler"; property: the "binding fuzz:
//            refusals as documented, otherwise the serial twin's bits" and its threaded twin
//            "binding fuzz with threads: init and destruction meet stragglers, the twin's bits";
//            static: PM_NONBLOCKING, by -Werror=function-effects in the tests (clang 20+).
// SEE:       ADR-0003 4.3 (S1), 5.2 (the job protocol and its note of 2026-12-19: who quiesces), 5.4
//            (late and absent participants); job_plan.hpp (the plan's units, pieces and memory);
//            rt/job.hpp (rt::JobPlan: drivers, phases, claims, counts); rt/executor.hpp (the
//            executor interface); cluster.hpp (the declarations, the Capacity fields, the serial step).
//
// How a cluster runs as a job. The front end owns the threads (ADR-0003 5.1): an executor hands
// a job to its participants, participant 0 being the caller, the audio thread. The cluster's job is
// an rt::JobPlan of one cluster, built from the cluster's plan at every prepare() in the block its
// init() carved (job_plan.hpp), and bound to one executor:
//
//   when             call                       what it does
//   plan time        bind_executor<Wait>(ex)    quiesce the executor bound before; zero the claim,
//                                               release and captured words; store the job function
//                                               for Wait and the driver for both values of Audit
//   audio, a block   run_job<Audit>(n, P)       one job of n samples (never across a tick) with at
//                                               most P participants: the driver runs them on the
//                                               caller, the units on whoever claims them
//   plan time        prepare()                  quiesce; rebuild the plan and the protocol's words
//   plan time        init(), the destructor     quiesce; forget the plan and the binding
//
// The driver (job_drive) is a step function, as rt::JobPlan calls it per stage of each sample. Here it
// runs the whole serial step on participant 0, between the hooks, and then opens the plan's three
// row phases, whose units have no work yet: the bits are the serial step's by construction, and the
// binding, the plan's tables, the claims and the quiescing run through the protocol with real
// participants. The P3 plan's next steps (P3.3's job path) move each row's work into its units
// (job_unit) and leave on the driver only the serial steps between the phases (S1).
//
// Who quiesces, and why (5.2's protocol note 1(c)). After run() returns, a worker may still be inside
// the job function: it found the job closed and is leaving, reading only the protocol's words and
// the plan's records (rt/job.hpp's R1). Rebuilding those, or freeing the memory they live in, while
// it reads would let a stale claim succeed or read freed memory. So every call that changes them
// first waits for the executor's quiesce(), off the audio thread: a bound cluster's prepare() (the
// plan and the words, rebuilt), its init() (the memory carved again, and the binding forgotten:
// bind again after it), its assembly's init() (StringKey's, BridgeKey's and KeyChord's carve the
// key's parts again before the cluster's init()), and the destructors (rt::JobPlan's, the cluster's
// last member, and the assemblies' own, before any of their parts goes). An arena a bound cluster
// was carved from must not be freed or reset before one of them, or quiesce(), has run.
//
// One part, one use. Two units stepping one object at once would race, and the serial step would
// advance it twice: the same bank added twice, a string's bank also added as a plain bank, the same
// string twice. add_bank and add_string accept them, and the serial step keeps doing so unchanged;
// a bound cluster's prepare() refuses such a topology (invalid_argument, the cluster unprepared), and
// so does bind_executor, by the parts' addresses (every bank's and every string's bank's, sorted).
//
// Not here: the plan's units and memory (job_plan.hpp); the protocol (rt/job.hpp); the pools (the
// tests' TestPool, P6's); the assemblies' hooks (assemblies/).

#include <cstdint>
#include <type_traits>

#include "pm/junctions/cluster.hpp"
#include "pm/junctions/job_plan.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/job.hpp"

namespace pm {

// ===========================================================================================================
// Plan time: binding, quiescing, the plan's build
// ===========================================================================================================

template <class T>
template <rt::WaitPolicy Wait, class Hooks>
Status Cluster<T>::bind_executor(rt::Executor& executor, Hooks* hooks) noexcept {
  static_assert(!rt::kEmbeddedBuild || Wait::kSerial, "the Cortex-M7 runs SerialSync only (ADR-0003 5.7)");
  // 1. The refusals, each before anything changes: a held fast cluster (its host steps it); no
  //    plan yet; an executor larger than the capacity's participant bound (a bound of 0: every one);
  //    a hooks type without its hooks; a topology that uses one part twice.
  if (owner_ != nullptr) return Status::invalid_argument;
  if (!initialized_) return Status::not_ready;
  if (executor.max_participants() > cap_.max_participants) return Status::invalid_argument;
  if constexpr (!std::is_same_v<Hooks, NoJobHooks>) {
    if (hooks == nullptr) return Status::invalid_argument;
  }
  if (uses_a_part_twice()) return Status::invalid_argument;
  // 2. The protocol's binding: the executor bound before quiesced (no worker inside fn), the claim,
  //    release and captured words zeroed (a new executor's generations start again), the job function
  //    for Wait stored (rt::JobPlan::bind; SerialSync needs an executor of one participant).
  if (const Status st = job_.template bind<Wait>(executor); st != Status::ok) return st;
  // 3. The driver for both values of Audit, and the hooks: a job picks one by its own Audit.
  job_drive_[0] = &Cluster::template job_drive<Hooks, false>;
  job_drive_[1] = &Cluster::template job_drive<Hooks, true>;
  job_hooks_ = static_cast<void*>(hooks);
  return Status::ok;
}

template <class T>
void Cluster<T>::unbind_executor() noexcept {
  job_.unbind();  // quiesces first
  job_drive_[0] = job_drive_[1] = nullptr;
  job_hooks_ = nullptr;
}

template <class T>
bool Cluster<T>::uses_a_part_twice() noexcept {
  // Every bank this cluster steps, and every string's bank: a string twice shows as its bank twice.
  const std::span<std::uintptr_t> parts = plan_.parts();
  if (parts.size() < static_cast<std::size_t>(n_banks_) + static_cast<std::size_t>(n_strings_)) return false;
  std::size_t n = 0;
  for (int b = 0; b < n_banks_; ++b)
    parts[n++] = reinterpret_cast<std::uintptr_t>(banks_[static_cast<std::size_t>(b)]);
  for (int s = 0; s < n_strings_; ++s)
    parts[n++] = reinterpret_cast<std::uintptr_t>(&strings_[static_cast<std::size_t>(s)].s->bank());
  return plan_.repeats(n);
}

template <class T>
Status Cluster<T>::build_job_plan() noexcept {
  // 1. The units and pieces from the slots prepare() has just built (the runs, the host rows).
  const bool built = plan_.build(n_strings_, n_hport_, [this](int s) noexcept {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    return PlanString{ss.hidx, ss.run, ss.sub >= 0, ss.sub >= 0 ? 0 : ss.s->bank().modes()};
  });
  if (!built) return Status::out_of_memory;  // never: the capacity bounds the strings and the rows
  // 2. The protocol's plan in the block init() carved, then each phase's preferred owners per cap.
  return job_init();
}

template <class T>
Status Cluster<T>::job_init() noexcept {
  // The protocol's records and words, carved again from the start of the block (zeroed: older than
  // every ticket) from the plan's spec; init quiesces a bound executor first. The block holds the
  // largest plan the capacity allows (ClusterPlan::job_granules), so a spec of this plan fits.
  static constexpr rt::UnitFn kUnits[kJobPhases] = {&Cluster::template job_unit<JobPhase::free>,
                                                    &Cluster::template job_unit<JobPhase::apply>,
                                                    &Cluster::template job_unit<JobPhase::advance>};
  SubArena block(plan_.job_block());
  if (const Status st = job_.init(block, plan_.spec(&Cluster::job_step, this, kUnits, cap_.max_participants));
      st != Status::ok)
    return st;
  // LPT's maps for every phase and cap (rt::JobPlan::init left identity maps in contiguous shares).
  for (int k = 0; k < kJobPhases; ++k)
    for (int cap = 1; cap <= cap_.max_participants; ++cap) {
      plan_.lpt(static_cast<JobPhase>(k), cap);
      if (const Status st =
              job_.set_preference(0, static_cast<std::uint32_t>(k), cap, plan_.order(), plan_.starts(cap));
          st != Status::ok)
        return st;  // never: lpt makes a permutation in shares
    }
  return Status::ok;
}

// ===========================================================================================================
// Per job: the entry, the driver, the units (no allocation, no locks, PM_NONBLOCKING)
// ===========================================================================================================

template <class T>
template <bool Audit>
Status Cluster<T>::run_job(int samples, int participants) noexcept PM_NONBLOCKING {
  // A held fast cluster is stepped by its host; an unbound one has no job function.
  if (owner_ != nullptr) return Status::invalid_argument;
  if (!job_.bound()) return Status::not_ready;
  // The driver reads the job's Audit (job_step); participant 0 writes it before the job is
  // published, and only participant 0 runs the driver. The protocol checks the length against the
  // next tick from the cluster's absolute clock (R10: a uint64 view of a negative clock keeps its
  // place modulo kControlPeriod, since 2^64 is a multiple of it), and the cap.
  job_audit_ = Audit;
  return job_.run(samples, participants, static_cast<std::uint64_t>(sample_time_));
}

template <class T>
int Cluster<T>::job_step(void* ctx, int sample, int stage, int participant) noexcept PM_NONBLOCKING {
  // The protocol's driver step for this cluster: the bound driver of the running job's Audit.
  Cluster& c = *static_cast<Cluster*>(ctx);
  const JobDriveFn drive = c.job_drive_[c.job_audit_ ? 1 : 0];
  return drive != nullptr ? drive(c, sample, stage, participant) : rt::kSampleEnd;
}

template <class T>
template <class Hooks, bool Audit>
int Cluster<T>::job_drive(Cluster& c, int sample, int stage, int /*participant*/) noexcept PM_NONBLOCKING {
  // The sample's stages. Stage 0: the hooks' start, then the whole serial step (its host updates at
  // a tick, its clock, every phase, its tick). On a cluster unprepared (never prepared, or a host
  // update failed at this tick) the sample ends there; otherwise the plan's row phases open in turn
  // (stages 1-3: their units have no work yet, cluster_job.hpp's overview), and the last stage ends
  // the sample with the hooks' tail and end, as an assembly's serial process() runs them after step().
  Hooks* const hooks = static_cast<Hooks*>(c.job_hooks_);
  switch (stage) {
    case 0:
      if constexpr (!std::is_same_v<Hooks, NoJobHooks>) hooks->template at_sample_begin<Audit>(sample);
      c.template step<Audit>();
      if (c.prepared_) return static_cast<int>(JobPhase::free);
      break;
    case 1:
      return static_cast<int>(JobPhase::apply);
    case 2:
      return static_cast<int>(JobPhase::advance);
    default:
      break;
  }
  if constexpr (!std::is_same_v<Hooks, NoJobHooks>) {
    hooks->template after_tail<Audit>(sample);
    hooks->template at_sample_end<Audit>(sample);
  }
  return rt::kSampleEnd;
}

template <class T>
template <JobPhase K>
void Cluster<T>::job_unit(void* /*ctx*/, std::uint32_t /*unit*/,
                          int /*participant*/) noexcept PM_NONBLOCKING {
  // A unit of phase K: its row's strings, or its piece on no row (ClusterPlan::pieces). No work yet:
  // the serial step on the driver has done the sample (the overview).
}

}  // namespace pm
