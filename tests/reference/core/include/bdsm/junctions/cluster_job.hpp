#pragma once
// -- Junctions / Cluster's job path: a cluster's samples shared out to an executor's participants --------
// OBJECT:    the definitions of Cluster's job path (ADR-0003 4, 5; the P3 plan, P3.3 to P3.5), included
//            at the end of cluster.hpp: binding an executor (bind_executor, unbind_executor, quiesce), a
//            job of up to one control period's samples on it (run_job), the inputs staged for a job's
//            samples (stage_bank_effort and the rest), the job's driver (schedule S1's serial steps and
//            the hooks), its units (the row phases' work, the strings' of a row in the strings form, a split
//            bank's and a split string's ranges, and the sub-stepped groups' work) and its trailing output
//            unit (the hooks' trail), as the job protocol (rt/job.hpp) calls them, and the plan's build at
//            prepare() (build_job_plan) with its preferred owners and the one-part-one-use check.
// INVARIANT: a job's samples give the bits of as many calls of step<Audit>() with the hooks around
//            each and the staged inputs added before each, every state, audit and per-sample vector
//            the same, signed zeros included, at every participant count, cap, row map and arrival
//            order (Level 0, ADR-0003 2.1); a job never crosses a control tick; no worker is inside a
//            job function while the plan, the protocol's words or the cluster's memory change (a
//            bound cluster's init(), prepare() and destructor, and its assembly's init() and
//            destructor, quiesce the executor first); a bound cluster steps no part twice; the job
//            functions are nonblocking (BDSM_NONBLOCKING) and allocate nothing.
// ENFORCED:  structural (every reduction across rows runs on the driver, in step()'s order; a unit
//            writes only its own row's chain and its own strings and bank, its own string, its own
//            range of a split bank or string, or its own sub-stepped group; the functions step() calls
//            are called unchanged, its other statements are copied with their arithmetic, a split bank's
//            and a split string's passes are the range forms of ModalBank and StringLayout, shown equal
//            to them by test_board_ranges.cpp and test_string_ranges.cpp); test: test_cluster_job.cpp
//            (twins in lockstep: the job path against step() through the serial executor and the test
//            pool's threads, PlanScene's board whole and split, its rows in the strings form, its strings
//            split, a chord's sub-stepped groups, the staged inputs, the hooks' places, the trailing
//            output unit, the unprepared cluster),
//            test_cluster_plan.cpp's "a job gives the serial step's bits at every participant count
//            and audit pattern", "set_bank_ranges refuses as documented, changing nothing",
//            "set_string_units and set_string_ranges refuse as documented, changing nothing",
//            "bind_executor refuses as documented, changing nothing", "a bound cluster refuses a
//            topology that uses a part twice; the serial step keeps accepting it", "who quiesces:
//            init(), prepare() and the destructor of a bound cluster",
//            "an assembly's init() and destructor quiesce its cluster's executor" and, with the test
//            pool's threads (in the tsan label), "prepare, init and destruction of a bound cluster with
//            every worker held as a straggler"; property: the "binding fuzz: refusals as documented,
//            otherwise the serial twin's bits" and its threaded twin "binding fuzz with threads: init
//            and destruction meet stragglers, the twin's bits"; static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests (clang 20+).
// SEE:       ADR-0003 2.2 (the reductions and their orders), 4.3 (S1), 4.8 (inputs inside a job), 5.2
//            (the job protocol and its note of 2026-12-19: who quiesces), 5.4 (late and absent
//            participants), 15.4 (strings as units), 4.3's note of 2026-12-21, item (e) (a string's
//            ranges); job_plan.hpp (the plan's units, pieces, memory and input log); multi_cluster_job.hpp
//            (these drivers and units in one job of several clusters); rt/job.hpp (rt::JobPlan: drivers,
//            phases, claims, counts); rt/executor.hpp (the executor interface); cluster.hpp (the
//            declarations, the Capacity fields, the serial step).
//
// How a cluster runs as a job. The front end owns the threads (ADR-0003 5.1): an executor hands a job
// to its participants, participant 0 being the caller, the audio thread. The cluster's job is an
// rt::JobPlan of one cluster, built from the cluster's plan at every prepare() in the block its
// init() carved (job_plan.hpp), and bound to one executor:
//
//   when             call                       what it does
//   plan time        bind_executor<Wait>(ex)    quiesce the executor bound before; zero the claim,
//                                               release and captured words; store the job function
//                                               for Wait and the driver for both values of Audit
//   audio, between   stage_bank_effort(s, ...)  an input for sample s of the next job, in the log
//   audio, a block   run_job<Audit>(n, P)       one job of n samples (never across a tick) with at
//                                               most P participants: the driver runs the serial
//                                               stages on the caller, the units run on whoever
//                                               claims them; the log is consumed
//   plan time        prepare()                  quiesce; rebuild the plan and the protocol's words
//   plan time        init(), the destructor     quiesce; forget the plan and the binding
//
// Several clusters that share nothing can also run in one job of one executor (multi_cluster_job.hpp's
// MultiClusterJob). Such a job takes the place of the binding and of run_job here; the driver and the units
// below are the same functions, and only who drives changes: participant 0 drives the job's first cluster,
// and whichever participant claims it any other's. So where this file says participant 0 of a driver, read
// there "the participant that drives the cluster".
//
// One sample of a job (ADR-0003 4.3's schedule S1). The driver (job_drive) is a step function: the
// protocol calls it stage by stage, and each stage runs serial work on participant 0 (the driver)
// and names the phase that follows, whose units every participant claims and runs; the next stage
// starts once every unit of it is done (its completion count). Which phases a sample opens depends on
// the plan (a split bank adds three; a row in the strings form two, and one more with a split string; two
// sub-stepped groups or more, two and their passes'), the job's Audit and the passes, so each stage leaves
// the next one's step (JobStep) in job_at_, and a step whose phase the plan lacks runs straight on. Labels:
// H the hooks, X a serial step on the driver, R the strings' units, by row (R1 also a split bank's mode
// ranges, R1b its port ranges; R1c and R4s of the strings form), B the banks' applies (B4a and B4b a split
// bank's ranges), F an audited fold, A6 the sub-stepped groups' functions (cluster_substep.hpp; the keys run
// at K times the rate, step A6 of milestone M3). (The R1, R3 and R5 here are phases, not rt/job.hpp's rules
// R1-R12, which this file names as rules.)
//
//   JobStep      label  work                                                        step()'s phase
//   start        H0     hooks->at_sample_begin                                      (before step())
//                X0     the host updates at a control tick, ++sample_time_, the     1, 2, 3
//                       sample's staged inputs into their rows, the live set for
//                       the sample; unprepared: the audit zeroed, then straight
//                       to H7
//                G0     units: a sub-stepped group's relation (substep_begin_group) 3
//   rows                R0H_ zeroed (a row with no string keeps +0); the beta slot  4
//                       of a split string on the generic path cleared
//                R1     units: a row's strings' free terms in string order, its     4
//                       R0H chain from +0 in a local, stored once; a rowless
//                       unit's free terms; a whole host bank's free pass; a split
//                       bank's mode range: its increments and known efforts' term;
//                       in the strings form a string's free pass and hybrid terms,
//                       a split string's mode range
//   free_ports   R1b    units: a split bank's port range: its flows, sums over      4
//                       every mode, elements; a split string's (only with either)
//   free_folds   R1c    units: a row in the strings form: its split strings'        4
//                       hybrid terms, then its R0H chain over every string's R0,
//                       in string order, from +0, stored once (only with one)
//   solve        X2     the driver's banks' free passes (bank order), f_start_, the 4, 5, 6
//                       host elimination, the junctions, every contact, e_S
//   pass         A6     each group judged at the solve, in group order: which runs   7
//                runs   units: a marked group's run (substep_run)                   7
//   resolve      A6     R0H_ again from every string, the host solved again; pass   7
//   scatter      X3     host_deltas, the effort rows cleared, e_S scattered in port 8 (steps 1, 2)
//                       order
//                R3     units: dashpot efforts, reactions chained onto the row's    8 (step 3)
//                       board effort from the scattered e_S; the modal passes, but
//                       in the strings form, whose split strings' efforts rows are
//                       written here
//   strings      R4s    units: a string's modal pass; a split string's mode range   8 (step 3)
//                       of it (only with a row in the strings form)
//   banks        B4     every bank's apply, in bank order; a plain job's split      8 (step 5)
//                       bank: its efforts kept and its quiet test (the driver's)
//                B4a    units, a plain job's split bank: a mode range's efforts'    8 (step 5)
//                       term and update
//   apply_ports  B4b    units: a port range's end flows over every mode, elements   8 (step 5)
//   advance      R5     units: every string's boundary advanced onto its host; a    8 (step 6;
//                       split string's port range: its end flows over every mode     step 3)
//   finish       F      audited: the strings' bank audits (string order), the       8 (steps 4-6)
//                       banks' (bank order), the boundary terms (string order)
//                X6     f_end_, the prediction error, the junctions, every          8 (steps 7-11)
//                       contact's tail, the known efforts cleared, the audit
//                G6     units: a group's commit, its books (substep_commit_group)   9
//   tick         A6     the books folded in group order, the step's one failure     9
//                X7     the sleep tick (every 32nd prepared sample)                 10
//   end          H7     hooks->after_tail, then hooks->at_sample_end                (after step())
//   (behind)     T      the trailing output unit, on the participant that claimed   (after step())
//                       it: hooks->trail for this sample, once H7 has ended it
//                       (only with Capacity::trailing_units and hooks that have it)
//
// and after the job's last trail, participant 0 calls hooks->after_job once (job_plan.hpp's "The
// trailing output unit").
//
// The G0, A6, runs and G6 rows exist only with sub-stepped groups. Their phases open for two groups or
// more (G0: with a begin to make, which a quiet group's last commit has seen to; a pass's: two marked ones,
// and at most kJobRunPhases passes); fewer run on the driver, in group order, by the same calls. A cluster
// with no unit (no string, hence no host bank and no group) runs every step in stage 0 and opens no phase.
// After the job's last sample the protocol releases the job's end (rt/job.hpp's rule R5), on a prepared
// cluster and an unprepared one alike.
//
// Why the bits are step()'s. Every reduction that crosses rows (the host elimination, the solve, the
// e_S scatter, the effort sums of a bank's ports, every audited sum, the tick's discards) runs on
// the driver in step()'s order, in the functions step() calls (host_free_phase, solve_phase,
// host_deltas, the sub-stepped passes) or in copies of step()'s own statements. What a unit runs
// touches its own row, bank, range or group: a row unit chains its row's R0H and its row's board effort in
// string order, whole, wherever it runs (ADR-0003 2.2), with the per-string functions step() calls
// (the run kernels on a sub-range of their segments, which is bit-identical to the whole run:
// string_layout.hpp; string_reaction_step; the banks' passes). Each string keeps the path prepare()
// chose for it. The completion counts order every write before every read across stages, and the
// protocol copies the caller's floating-point control to every worker (rt/job.hpp's rule R9). So no bit
// depends on who runs a unit, or when. The reorderings that are still exact:
// - the audited folds read stored state after the boundaries advance, not interleaved with the
//   applies: a string's bank audit, a bank's audit and a string's boundary terms are not written
//   again before the folds read them, and the folds add them in apply_phase's order;
// - a row's R0H is zeroed by the driver and then stored once by its unit, not chained in place: the
//   same chain from +0, in a register;
// - a bank's free pass runs in R1 (R1 and R1b, split) or before X2's elimination, not before every
//   string's: no string's pass reads a bank's state, nor a bank's a string's;
// - the groups' begins, runs and commits run in any order, each group's work reading what its phase
//   does not write (the host's effort rows, solved deltas and boundaries) and writing its own group;
//   a pass's decisions come before its runs, not between them, since a decision reads its own group and
//   the solve alone; and the commits' books are added after every commit, each audit field in the same
//   chain over the groups as when each commit is followed by its booking (substep_commit);
// - in the strings form, a row's chains run in its folds, after every string's R0 is known (R1c) and before
//   any of its strings' modes move (R3): R0H adds the same R0s in string order from +0, and a reaction reads
//   its own string's free terms, its interior efforts (its dashpot's made just before it, as in step()) and
//   the solve's deltas, none of which a modal pass writes; the modal passes then run in any order, each
//   writing its own string, with the efforts its reaction was made from;
// - a split string's passes run in the range form of the path it is on (string_layout.hpp's or
//   modal_bank.hpp's "The range form", which say why the bits are the whole kernels'): its hybrid terms
//   after the count that closes its port ranges (R1b), its efforts row before its mode ranges (R4s), its end
//   flows with the boundary advances (R5), which read none of them, and before X6, which does;
// - a split bank's passes run as ModalBank's range form: each mode's work in the one unit that holds
//   it, each port's sum over every mode whole in the one unit that holds the port, after the count
//   that closes the mode ranges, its elements after it in element order (modal_bank.hpp's "Why the
//   bits are free_pass's and apply<false>'s"); the driver's part of the apply (the solved efforts kept,
//   the quiet test) runs before B4a, and a bank's other applies, on the driver, touch no other bank.
//
// The trailing unit's bits are the serial loop's as far as its hooks make them so: trail runs in sample
// order, one participant for the whole job, on what H7 captured of its sample (its writes come before
// the captured word's release, which trail's acquire follows), and nothing it writes is read by the
// cluster or by the driver before after_job. Which state is captured and which is the unit's own is the
// hooks' contract (bridge_key.hpp's "The trailing output unit").
//
// Two departures from ADR-0003 4.3's S1, both the same bits as step() (the P3 plan's question 4(f)):
// the known efforts' rows are cleared at the end of the sample (X6), as step() clears them, not by the
// free pass that reads them (4.8; the parallel schedule S2 needs that, the P3 plan's P4); and every
// contact's tail runs serially in X6, the live ones' in the loops and the idle ones' in live_tails, which
// takes a range of keys so that they can become units of the next fork (S2's, P4).
//
// The live set (cluster_live.hpp). The driver keeps it, by the calls step() makes at the same places: X0
// (live_begin), X2 and each pass's solve (host_free_phase and the contact solve ask it), X6 (live_end). It is
// a function of the cluster's state alone, so every participant count has the same set at every sample. The
// units do not see it: every string is stepped, whoever's key it is under, and a hammer hosts no string, so
// its passes are the driver's (X2, B4), which go over the set's banks. Which sub-stepped groups are quiet is
// the driver's to say as well, in X0 and in each pass (A6: quiet_admit), and those it leaves quiet are not
// judged; their begins and commits, by their short path, are the units' (G0, G6), each its own group's.
//
// Inputs inside a job (ADR-0003 4.8). Per-step calls (external_bank_effort) before run_job act at the
// job's first sample; the efforts of its later samples are staged in the input log with their sample,
// in sample order (cluster.hpp's "The job's inputs"), and X0 adds them at their sample in the order
// they were staged, by the per-step calls themselves, before the groups begin (a fast cluster's
// rows too) and before any free pass reads a row: exactly where a caller's per-step calls land
// before step(). step() itself neither reads nor clears the log.
//
// Who quiesces, and why (5.2's protocol note 1(c)). After run() returns, a worker may still be inside
// the job function: it found the job closed and is leaving, reading only the protocol's words and
// the plan's records (rt/job.hpp's rule R1). Rebuilding those, or freeing the memory they live in, while
// it reads would let a stale claim succeed or read freed memory. So every call that changes them
// first waits for the executor's quiesce(), off the audio thread: a bound cluster's prepare() (the
// plan and the words, rebuilt), its init() (the memory carved again, and the binding forgotten:
// bind again after it), its assembly's init() (StringKey's, BridgeKey's, KeyChord's and Piano's carve
// their parts again before the cluster's init()), and the destructors (rt::JobPlan's, the cluster's
// last member, and the assemblies' own, before any of their parts goes). An arena a bound cluster
// was carved from must not be freed or reset before one of them, or quiesce(), has run. In a job of several
// clusters the same calls quiesce that job's executor (multi_cluster_job.hpp's table says what they leave
// of the job).
//
// One part, one use. Two units stepping one object at once would race, and the serial step would
// advance it twice: the same bank added twice, a string's bank also added as a plain bank, the same
// string twice. add_bank and add_string accept them, and the serial step keeps doing so unchanged;
// a bound cluster's prepare() refuses such a topology (invalid_argument, the cluster unprepared), and
// so does bind_executor, by the parts' addresses (every bank's and every string's bank's, sorted).
//
// Not here: the plan's units and memory (job_plan.hpp); the protocol (rt/job.hpp); the pools (the
// tests' TestPool, P6's); the assemblies' hooks (assemblies/); a split bank's or string's arithmetic (the
// range forms of modal_bank.hpp and string_layout.hpp) and a group's (cluster_substep.hpp).

#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm {

// ===========================================================================================================
// Plan time: binding, quiescing, the plan's build
// ===========================================================================================================

template <class T>
template <rt::WaitPolicy Wait, class Hooks>
Status Cluster<T>::bind_executor(rt::Executor& executor, Hooks* hooks) noexcept {
  static_assert(!rt::kEmbeddedBuild || Wait::kSerial, "the Cortex-M7 runs SerialSync only (ADR-0003 5.7)");
  static_assert(TrailsAsDocumented<Hooks>,
                "hooks that name a trail or an after_job have trail<Audit>(int) and after_job<Audit>(int), "
                "both noexcept");
  // 1. The refusals, each before anything changes: a held fast cluster (its host steps it); no
  //    plan yet; a member of a job of several clusters (that job has its executor); an executor larger
  //    than the capacity's participant bound (a bound of 0: every one); a hooks type without its hooks;
  //    hooks with a trailing unit where the plan has none; a topology that uses one part twice.
  if (owner_ != nullptr) return Status::invalid_argument;
  if (!initialized_) return Status::not_ready;
  if (multi_job_ != nullptr) return Status::invalid_argument;
  if (executor.max_participants() > cap_.max_participants) return Status::invalid_argument;
  if constexpr (!std::is_same_v<Hooks, NoJobHooks>) {
    if (hooks == nullptr) return Status::invalid_argument;
  }
  if constexpr (TrailingJobHooks<Hooks>) {
    if (cap_.trailing_units == 0) return Status::invalid_argument;  // their trail would never run
  }
  if (uses_a_part_twice()) return Status::invalid_argument;
  // 2. The protocol's binding: the executor bound before quiesced (no worker inside fn), the claim,
  //    release and captured words zeroed (a new executor's generations start again), the job function
  //    for Wait stored (rt::JobPlan::bind; SerialSync needs an executor of one participant).
  if (const Status st = job_.template bind<Wait>(executor); st != Status::ok) return st;
  // 3. The driver for both values of Audit, and the hooks.
  set_hooks(hooks);
  return Status::ok;
}

template <class T>
template <class Hooks>
void Cluster<T>::set_hooks(Hooks* hooks) noexcept {
  // The driver for both values of Audit: a job picks one by its own (job_step).
  forget_hooks();
  job_drive_ = &Cluster::template job_drive<Hooks, false>;
  job_drive_audited_ = &Cluster::template job_drive<Hooks, true>;
  job_hooks_ = static_cast<void*>(hooks);
  // Their trailing output unit, if they have one (a cluster whose plan has the unit runs it empty for
  // hooks without a trail).
  if constexpr (TrailingJobHooks<Hooks>) {
    job_trail_ = &Cluster::template hooks_trail<Hooks, false>;
    job_trail_audited_ = &Cluster::template hooks_trail<Hooks, true>;
    job_after_ = &Cluster::template hooks_after<Hooks, false>;
    job_after_audited_ = &Cluster::template hooks_after<Hooks, true>;
  }
}

template <class T>
void Cluster<T>::forget_hooks() noexcept {
  job_drive_ = job_drive_audited_ = nullptr;
  job_hooks_ = nullptr;
  job_trail_ = job_trail_audited_ = nullptr;
  job_after_ = job_after_audited_ = nullptr;
}

template <class T>
void Cluster<T>::unbind_executor() noexcept {
  leave_multi_job();
  job_.unbind();  // quiesces first
  forget_hooks();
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
  // 1. What the plan needs to know, from the slots prepare() has just built (the runs, the host rows). A
  //    string: its row, its run, whether a group steps it; host-rate, its modes and ports, and what a split
  //    cuts: a run string's padded slots, a per-bank one's modes, between whole blocks of the kernels that
  //    step it (one to four ports; the generic path cuts anywhere). The fused range forms step no one-port
  //    element, so a string whose bank holds any stays whole, on the generic path too.
  const auto string_info = [this](int s) noexcept {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    PlanString d;
    d.row = ss.hidx;
    d.run = ss.run;
    d.substep = ss.sub >= 0;
    if (d.substep) return d;  // its group's fast cluster moves its modes
    const ModalBank<T>& bank = ss.s->bank();
    d.modes = bank.modes();
    d.ports = bank.ports();
    d.slots = ss.run >= 0 ? runs_[static_cast<std::size_t>(ss.run)].layout->segment_slots(segment_of(ss, s))
                          : d.modes;
    d.block =
        d.ports <= ModalBank<T>::kMaxBlockPorts ? static_cast<int>(ModalBank<T>::block_modes(d.ports)) : 1;
    d.splits = bank.elements() == 0;
    return d;
  };
  //    A bank: a host is a bank a string hangs on, the banks build_hosts lists, whose sleep build_sleep_locks
  //    has refused and locked (the range form needs the bank awake).
  const auto bank_info = [this](int b) noexcept {
    const ModalBank<T>& bank = *banks_[static_cast<std::size_t>(b)];
    bool host = false;
    for (int h = 0; h < n_hosts_ && !host; ++h) host = hosts_[static_cast<std::size_t>(h)].bank == b;
    return PlanBankInfo{host, bank.ports() > ModalBank<T>::kMaxBlockPorts, bank.modes(), bank.ports()};
  };
  //    A sub-stepped group's cost: a run's mode steps, its strings' modes times K.
  const auto group_cost = [this](int gi) noexcept {
    const SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    double modes = 0.0;
    for (int k = 0; k < g.n_str_; ++k) modes += static_cast<double>(g.str_[k].modes);
    return modes * static_cast<double>(g.K_);
  };
  // 2. The plan. It is refused only where the strings asked to be units or split need more than
  //    Capacity::string_units: the capacity bounds every other count, and the asks keep every split within
  //    the range room.
  if (!plan_.build(n_strings_, n_hport_, n_banks_, n_groups_, string_info, bank_info, group_cost))
    return Status::out_of_memory;
  // 3. The protocol's plan in the block init() carved, then each table's preferred owners per cap.
  return job_init();
}

template <class T>
rt::JobSpec Cluster<T>::job_spec(int participants) noexcept {
  static constexpr rt::UnitFn kUnits[kJobPhases] = {
      &Cluster::template job_unit<JobPhase::free>,         &Cluster::template job_unit<JobPhase::apply>,
      &Cluster::template job_unit<JobPhase::advance>,      &Cluster::template job_unit<JobPhase::free_ports>,
      &Cluster::template job_unit<JobPhase::apply_modes>,  &Cluster::template job_unit<JobPhase::apply_ports>,
      &Cluster::template job_unit<JobPhase::group_begin>,  &Cluster::template job_unit<JobPhase::group_run>,
      &Cluster::template job_unit<JobPhase::group_commit>, &Cluster::template job_unit<JobPhase::free_folds>,
      &Cluster::template job_unit<JobPhase::apply_strings>};
  static_assert(kJobRunPhases >= SubstepGroup<T>::kMaxPasses, "the regular reruns' passes open phases");
  return plan_.spec(&Cluster::job_step, this, kUnits, &Cluster::job_trail, &Cluster::job_mix, participants);
}

template <class T>
Status Cluster<T>::job_init() noexcept {
  // The protocol's records and words, carved again from the start of the block (zeroed: older than
  // every ticket) from the plan's spec; init quiesces a bound executor first. The block holds the
  // largest plan the capacity allows (ClusterPlan::job_granules), so a spec of this plan fits.
  SubArena block(plan_.job_block());
  if (const Status st = job_.init(block, job_spec(cap_.max_participants)); st != Status::ok) return st;
  return job_preferences(job_, 0, cap_.max_participants);
}

template <class T>
Status Cluster<T>::job_preferences(rt::JobPlan& job, std::uint32_t index, int participants) noexcept {
  // LPT's maps for every table and cap (rt::JobPlan::init left identity maps in contiguous shares).
  for (int t = 0; t < kJobTables; ++t)
    for (int cap = 1; cap <= participants; ++cap) {
      plan_.lpt(static_cast<JobTable>(t), cap);
      if (const Status st =
              job.set_preference(index, static_cast<std::uint32_t>(t), cap, plan_.order(), plan_.starts(cap));
          st != Status::ok)
        return st;  // never: lpt makes a permutation in shares
    }
  return Status::ok;
}

// ===========================================================================================================
// Per job: the staged inputs, the entry (no allocation, no locks, BDSM_NONBLOCKING)
// ===========================================================================================================

template <class T>
bool Cluster<T>::has_bank_row(int bank, int port) const noexcept BDSM_NONBLOCKING {
  return bank >= 0 && bank < n_banks_ && port >= 0 &&
         port < banks_[static_cast<std::size_t>(bank)]->ports() &&
         port < bank_room_[static_cast<std::size_t>(bank)];
}

template <class T>
bool Cluster<T>::has_string_row(int string, int port) const noexcept BDSM_NONBLOCKING {
  return string >= 0 && string < n_strings_ && port >= 0 &&
         port < strings_[static_cast<std::size_t>(string)].s->interior_ports();
}

template <class T>
Status Cluster<T>::stage_bank_effort(int sample, int bank, int port, double e) noexcept BDSM_NONBLOCKING {
  if (!has_bank_row(bank, port)) return Status::invalid_argument;
  return stage_input(sample, JobInput{e, bank, -1, static_cast<std::int16_t>(port), JobInputTarget::bank, 0});
}

template <class T>
Status Cluster<T>::stage_string_effort(int sample, int string, int port, double e) noexcept BDSM_NONBLOCKING {
  if (!has_string_row(string, port)) return Status::invalid_argument;
  return stage_input(sample,
                     JobInput{e, string, -1, static_cast<std::int16_t>(port), JobInputTarget::string, 0});
}

template <class T>
Status Cluster<T>::stage_fast_bank_effort(int group, int sample, int bank, int port,
                                          double e) noexcept BDSM_NONBLOCKING {
  if (group < 0 || group >= n_groups_) return Status::invalid_argument;
  const SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(group)];
  // Only a group this cluster holds: its fast cluster cannot be initialized again while it is held, so a
  // checked row stays there until the job, unless its bank or string is itself initialized again with fewer
  // ports, or a prepare() that fails gives the group back in between (replay_input looks again).
  if (g.holder_ != this) return Status::not_ready;
  if (!g.fast_->has_bank_row(bank, port)) return Status::invalid_argument;
  return stage_input(sample,
                     JobInput{e, bank, group, static_cast<std::int16_t>(port), JobInputTarget::fast_bank, 0});
}

template <class T>
Status Cluster<T>::stage_fast_string_effort(int group, int sample, int string, int port,
                                            double e) noexcept BDSM_NONBLOCKING {
  if (group < 0 || group >= n_groups_) return Status::invalid_argument;
  const SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(group)];
  if (g.holder_ != this) return Status::not_ready;  // as stage_fast_bank_effort
  if (!g.fast_->has_string_row(string, port)) return Status::invalid_argument;
  return stage_input(
      sample, JobInput{e, string, group, static_cast<std::int16_t>(port), JobInputTarget::fast_string, 0});
}

template <class T>
Status Cluster<T>::stage_input(int sample, JobInput in) noexcept BDSM_NONBLOCKING {
  // The caller checked the target's indices; here the cluster, a running job, the sample (on the
  // caller's int, before it narrows into the entry), the sample order, then the room.
  if (owner_ != nullptr) return Status::invalid_argument;  // a fast cluster: its host stages for it
  if (multi_job_ != nullptr && job_drive_ == nullptr)      // stepped whole in a job of several: no driver
    return Status::invalid_argument;                       // would add it at its sample
  if (job_running_) return Status::not_ready;              // a hook: the running job reads the log
  if (sample < 0 || sample >= kControlPeriod) return Status::invalid_argument;
  in.sample = static_cast<std::uint8_t>(sample);
  const std::span<const JobInput> staged = plan_.inputs();
  if (!staged.empty() && in.sample < staged.back().sample) return Status::invalid_argument;  // sample order
  return plan_.push_input(in) ? Status::ok : Status::out_of_memory;
}

template <class T>
template <bool Audit>
Status Cluster<T>::run_job(int samples, int participants) noexcept BDSM_NONBLOCKING {
  // A held fast cluster is stepped by its host; an unbound one has no job function; a call from
  // inside one of this cluster's jobs (a hook) is refused before it writes what the running job
  // reads (its Audit, the log's cursor).
  if (owner_ != nullptr) return Status::invalid_argument;
  if (!job_.bound() || job_running_) return Status::not_ready;
  // The staged inputs were staged for this job: one beyond its samples would be dropped, so the
  // job is refused and the log kept (the log's samples never decrease: its last is its latest).
  const std::span<const JobInput> staged = plan_.inputs();
  if (!staged.empty() && static_cast<int>(staged.back().sample) >= samples) return Status::invalid_argument;
  // The driver reads the job's Audit (job_step) and the units read it after their claim; participant
  // 0 writes it before the job is published, and only participant 0 runs the driver. The protocol
  // checks the length against the next tick from the cluster's absolute clock (rule R10: a uint64 view of
  // a negative clock keeps its place modulo kControlPeriod, since 2^64 is a multiple of it), and the cap.
  job_opens(Audit);
  const Status st = job_.run(samples, participants, static_cast<std::uint64_t>(sample_time_));
  job_closes(st == Status::ok);
  return st;
}

template <class T>
int Cluster<T>::job_step(void* ctx, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING {
  // The protocol's driver step for this cluster: the bound driver of the running job's Audit.
  Cluster& c = *static_cast<Cluster*>(ctx);
  const JobDriveFn drive = c.job_audit_ ? c.job_drive_audited_ : c.job_drive_;
  return drive != nullptr ? drive(c, sample, stage, participant) : rt::kSampleEnd;
}

template <class T>
void Cluster<T>::job_trail(void* ctx, int sample, int /*participant*/) noexcept BDSM_NONBLOCKING {
  // The trailing output unit's sample: the bound hooks' trail of the running job's Audit, which
  // participant 0 wrote before it published the job (as the units read it, after the claim).
  const Cluster& c = *static_cast<Cluster*>(ctx);
  const JobTrailFn trail = c.job_audit_ ? c.job_trail_audited_ : c.job_trail_;
  if (trail != nullptr) trail(c.job_hooks_, sample);
}

template <class T>
void Cluster<T>::job_mix(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
  // Participant 0, once the trailing unit is counted (its writes visible): the hooks' after_job.
  const Cluster& c = *static_cast<Cluster*>(ctx);
  const JobTrailFn after = c.job_audit_ ? c.job_after_audited_ : c.job_after_;
  if (after != nullptr) after(c.job_hooks_, samples);
}

template <class T>
template <class Hooks, bool Audit>
void Cluster<T>::hooks_trail(void* hooks, int sample) noexcept BDSM_NONBLOCKING {
  static_cast<Hooks*>(hooks)->template trail<Audit>(sample);
}

template <class T>
template <class Hooks, bool Audit>
void Cluster<T>::hooks_after(void* hooks, int samples) noexcept BDSM_NONBLOCKING {
  static_cast<Hooks*>(hooks)->template after_job<Audit>(samples);
}

// ===========================================================================================================
// Per sample: the driver and its serial stages (the overview's table; participant 0)
// ===========================================================================================================

template <class T>
template <class Hooks, bool Audit>
int Cluster<T>::job_drive(Cluster& c, int sample, int stage, int /*participant*/) noexcept BDSM_NONBLOCKING {
  // The sample's steps, each the serial work before a phase (the overview's table). The protocol calls
  // stage 0, then stage k + 1 once the phase stage k named is complete; returning kSampleEnd ends the
  // sample. Which phases a sample opens depends on the plan and the job's Audit, so each stage leaves
  // the next one's step in job_at_; a step whose phase the plan does not have runs on to the next.
  Hooks* const hooks = static_cast<Hooks*>(c.job_hooks_);
  JobStep at = stage == 0 ? JobStep::start : c.job_at_;
  for (;;) {
    switch (at) {
      case JobStep::start:
        // H0, before anything of the sample: an assembly takes its energy before step() (and before
        // a tick's host update, which may book parametric work).
        if constexpr (!std::is_same_v<Hooks, NoJobHooks>) hooks->template at_sample_begin<Audit>(sample);
        c.template job_start<Audit>(sample);
        // Unprepared (never prepared, or a host update failed just now): step() returns here, so the
        // job opens no phase and runs no tick on a plan that may be stale; the hooks still close the
        // sample, as an assembly's process() runs its work around such a step.
        if (!c.prepared_) {
          at = JobStep::end;
          break;
        }
        // G0: a phase where two groups or more have a begin to make; one group's runs here (none: nothing, as
        // where every group is quiet and its last commit has formed what its begin would).
        c.job_at_ = JobStep::rows;
        if (c.group_begins_ > 1) return static_cast<int>(JobPhase::group_begin);
        if (c.group_begins_ > 0) c.template substep_begin<Audit>();
        at = JobStep::rows;
        break;
      case JobStep::rows:
        // Every row's R0H from +0 (free_phase's zeroing): a unit stores its row's chain over it, and a
        // row no string hangs on (a junction's port) keeps +0.
        for (int a = 0; a < c.n_hport_; ++a) c.R0H_[static_cast<std::size_t>(a)] = 0.0;
        // No unit: no string, hence no host bank, nothing split and no phase; every step on the driver.
        if (c.plan_.units() == 0) {
          at = JobStep::solve;
          break;
        }
        if (c.plan_.string_mode_ranges() > 0) c.clear_split_betas();
        c.job_at_ = JobStep::free_ports;
        return static_cast<int>(JobPhase::free);
      case JobStep::free_ports:
        // R1b, once R1's mode ranges have stored every mode's increment the port sums read.
        if (c.plan_.table_units(JobTable::free_ports) == 0) {
          at = JobStep::free_folds;
          break;
        }
        c.job_at_ = JobStep::free_folds;
        return static_cast<int>(JobPhase::free_ports);
      case JobStep::free_folds:
        // R1c, for the rows in the strings form, once every string's flow sums are in: a unit string's R0
        // since R1, a split one's made here from the rows R1b wrote.
        if (c.plan_.table_units(JobTable::folds) == 0) {
          at = JobStep::solve;
          break;
        }
        c.job_at_ = JobStep::solve;
        return static_cast<int>(JobPhase::free_folds);
      case JobStep::solve:
        c.job_solve();
        c.job_solves_ = 1;
        c.job_run_phases_ = 0;
        at = c.n_groups_ > 0 ? JobStep::pass : JobStep::scatter;
        break;
      case JobStep::pass: {
        // A6's pass at the latest solve: the decisions first, in group order, then the runs, as units
        // when several groups run (and the sample has a phase left for them), else here in group order.
        const int marked = c.job_judge();
        if (marked == 0) {
          c.substep_passes_end(c.job_solves_);
          at = JobStep::scatter;
          break;
        }
        c.job_at_ = JobStep::resolve;
        if (marked > 1 && c.job_run_phases_ < kJobRunPhases) {
          ++c.job_run_phases_;
          return static_cast<int>(JobPhase::group_run);
        }
        for (int g = 0; g < c.n_groups_; ++g) c.template unit_group_run<Audit>(g);
        at = JobStep::resolve;
        break;
      }
      case JobStep::resolve:
        c.substep_resolve(c.job_failures0_);
        ++c.job_solves_;
        at = JobStep::pass;
        break;
      case JobStep::scatter:
        c.job_scatter();
        if (c.plan_.units() == 0) {
          at = JobStep::banks;
          break;
        }
        c.job_at_ = JobStep::strings;
        return static_cast<int>(JobPhase::apply);
      case JobStep::strings:
        // R4s, once R3 has made every reaction (and a split string's efforts row) from the free terms the
        // modal passes leave behind.
        if (c.plan_.table_units(JobTable::strings) == 0) {
          at = JobStep::banks;
          break;
        }
        c.job_at_ = JobStep::banks;
        return static_cast<int>(JobPhase::apply_strings);
      case JobStep::banks:
        c.template job_banks<Audit>();
        // A plain job's split banks: B4a's mode ranges, then B4b's port ranges. An audited job ran
        // every apply whole (job_banks): its dissipation is one chain in mode order.
        if (Audit || c.plan_.mode_ranges() == 0) {
          at = JobStep::advance;
          break;
        }
        c.job_at_ = JobStep::apply_ports;
        return static_cast<int>(JobPhase::apply_modes);
      case JobStep::apply_ports:
        // B4b, once B4a's mode ranges have stored every mode's v+ the port sums read.
        c.job_at_ = JobStep::advance;
        return static_cast<int>(JobPhase::apply_ports);
      case JobStep::advance:
        if (c.plan_.units() == 0) {
          at = JobStep::finish;
          break;
        }
        c.job_at_ = JobStep::finish;
        return static_cast<int>(JobPhase::advance);
      case JobStep::finish:
        c.template job_finish<Audit>();
        // G6: a phase for two groups or more; one group's commit runs here.
        c.job_at_ = JobStep::tick;
        if (c.n_groups_ > 1) return static_cast<int>(JobPhase::group_commit);
        if (c.n_groups_ > 0) c.template unit_group_commit<Audit>(0);
        at = JobStep::tick;
        break;
      case JobStep::tick:
        if (c.n_groups_ > 0) c.template job_fold_groups<Audit>();
        c.template job_tick<Audit>();
        at = JobStep::end;
        break;
      case JobStep::end:
        // H7: the catch after the commit and the tick (it reads the contacts' compressions the commit
        // rewrites), then the sample's outputs and balance, as an assembly's process() runs them after
        // step().
        if constexpr (!std::is_same_v<Hooks, NoJobHooks>) {
          hooks->template after_tail<Audit>(sample);
          hooks->template at_sample_end<Audit>(sample);
        }
        return rt::kSampleEnd;
    }
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::job_start(int sample) noexcept BDSM_NONBLOCKING {
  // X0. 1. step()'s phase 1: at a control tick with strings staged, the host update service, before
  //        anything reads their Z; only a tick's update is this sample's parametric work.
  if (prepared_ && n_pend_ > 0 && sample_time_ % kControlPeriod == 0) {
    (void)apply_host_updates<Audit>();  // reports this sample's sample_time()
    if constexpr (Audit) audit_.parametric_work = last_host_update_.parametric_work;
  } else if constexpr (Audit) {
    audit_.parametric_work = 0.0;
  }
  // 2. step()'s phase 2: the clock counts every sample, prepared or not.
  ++sample_time_;
  // 3. The sample's staged inputs, in the order staged, by the per-step calls themselves: where a
  //    caller's calls before step() land (no update or clock reads or writes these rows).
  const std::span<const JobInput> staged = plan_.inputs();
  while (job_input_next_ < staged.size() && static_cast<int>(staged[job_input_next_].sample) == sample)
    replay_input(staged[job_input_next_++]);
  // 4. Unprepared: step()'s early return leaves an all-zero audit. Prepared: the live set for this sample, as
  //    step() finds it, after the updates and the known efforts and before anything reads the parts.
  if (!prepared_) {
    if constexpr (Audit) audit_ = ClusterAudit{};
  } else {
    if (rates_behind_) [[unlikely]]
      settle_released();
    if (watches_rows()) live_begin<Audit>();
  }
}

template <class T>
void Cluster<T>::replay_input(const JobInput& in) noexcept BDSM_NONBLOCKING {
  // The input's row is looked for again, and the effort dropped where it is gone. 1. The row's cluster: this
  // one, or the fast cluster of a group this cluster still holds (since the effort was staged, a prepare()
  // that failed may have given the group back, and its client may have initialized the fast cluster again).
  Cluster* c = this;
  if (in.target == JobInputTarget::fast_bank || in.target == JobInputTarget::fast_string) {
    const SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(in.group)];
    if (g.holder_ != this) return;
    c = g.fast_;
  }
  // 2. The row there (a client may have initialized a bank or a string again with fewer ports, or a group's
  //    fast cluster with fewer parts), and the per-step call the input names, with its own +=: the sum and
  //    its order are the caller's.
  if (in.target == JobInputTarget::bank || in.target == JobInputTarget::fast_bank) {
    if (c->has_bank_row(in.index, in.port)) c->external_bank_effort(in.index, in.port, in.effort);
  } else if (c->has_string_row(in.index, in.port)) {
    c->external_string_effort(in.index, in.port, in.effort);
  }
}

template <class T>
void Cluster<T>::job_solve() noexcept BDSM_NONBLOCKING {
  // X2. 1. The free passes R1 and R1b did not run: every bank the plan left on the driver (one that
  //        hosts no string), in bank order, but for the resting hammers outside the live set. Each touches
  //        its own bank alone, so this order and the units' give the bits of free_phase's.
  for (const int b : lists_.banks) {
    if (plan_.bank(b).role != BankRole::driver) continue;
    banks_[static_cast<std::size_t>(b)]->free_pass(&bank_ext_[bank_row(b)]);
  }
  // 2. Every solver port's start-of-step flow (free_phase's step 3: after every free pass, which
  //    moves flow_now to the last end flow).
  start_flows();
  // 3. The host elimination and the effort solve, as step() runs them (phases 5 and 6), with the
  //    failure count before the first solve kept for the passes and the commit.
  host_free_phase();
  job_failures0_ = newton_failures_;
  solve_phase();
}

template <class T>
int Cluster<T>::job_judge() noexcept BDSM_NONBLOCKING {
  // substep_passes' decisions (phase 7) for every group, in group order, with every run left for after
  // the last: a decision reads its own group and the solve's deltas, which no run changes. The mark is
  // the group's own place; the run's unit reads the flows again from the same deltas (unit_group_run).
  // A quiet group (quiet_admit) is not asked: its mark stays off, as the last pass of a sample leaves all.
  host_deltas();
  quiet_admit();
  const bool last_solve = job_solves_ >= SubstepGroup<T>::kMaxPasses;
  double v[SubstepGroup<T>::kMaxStrings];
  int marked = 0;
  for (int i = 0; i < n_awake_; ++i) {
    const int gi = awake_[static_cast<std::size_t>(i)];
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    substep_flows(g, v);
    const bool run = substep_judge(g, v, last_solve);
    plan_.group(gi).run = run;
    marked += run ? 1 : 0;
  }
  return marked;
}

template <class T>
void Cluster<T>::job_scatter() noexcept BDSM_NONBLOCKING {
  // X3 (apply_phase's steps 1 and 2). 1. The host deltas of the solved efforts (already formed by
  //    the passes after their last solve).
  if (!deltas_fresh_) host_deltas();
  deltas_fresh_ = false;
  // 2. The effort rows start with the solver-port efforts at their ports, so that R3's chain onto a row's
  //    board effort starts from the scattered e_S, as in step().
  scatter_efforts();
}

template <class T>
template <bool Audit>
void Cluster<T>::job_banks() noexcept BDSM_NONBLOCKING {
  // B4 (apply_phase's step 5): every bank, in bank order; a host's efforts now hold every string's
  // -w Rbar (R3), so its end flow is flow_now + delta to rounding. The audits are folded later, in
  // apply_phase's order (job_finish): a bank's audit is not written again before then. A plain job's
  // split bank gets only its driver part here, its solved efforts kept and its quiet test made
  // (apply_ranges_begin); B4a's and B4b's units then run its modes and ports, and no unit of either
  // reads another bank, so each bank's apply is whole in its own order, as apply<false> runs it. (Over the
  // live set's banks: a resting hammer outside it would end where it is.)
  for (const int b : lists_.banks) {
    const double* e = &bank_eff_[bank_row(b)];
    if (!Audit && plan_.bank(b).role == BankRole::split)
      banks_[static_cast<std::size_t>(b)]->apply_ranges_begin(e);
    else
      banks_[static_cast<std::size_t>(b)]->template apply<Audit>(e);
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::job_finish() noexcept BDSM_NONBLOCKING {
  // The audited folds, in apply_phase's interleaved order (its steps 4, 5 and 6), from stored state:
  // R3 wrote each string's bank audit, B4 each bank's, R5 advanced each boundary, and nothing has
  // written them since. Each sum is one chain on the driver (ADR-0003 2.2), so it does not matter
  // which participant ran which unit. The audit's sums are read only by an audited job
  // (maybe_unused: a plain one never reads them).
  [[maybe_unused]] double ext_work = 0.0;
  [[maybe_unused]] double dissipated = 0.0;
  [[maybe_unused]] double gross = 0.0;
  [[maybe_unused]] double high_band = 0.0;
  [[maybe_unused]] double damper = 0.0;
  if constexpr (Audit) {
    // F3. The strings' banks' audits, in string order (a sub-stepped string's group books its own at
    //     its commit).
    for (int s = 0; s < n_strings_; ++s) {
      if (strings_[static_cast<std::size_t>(s)].sub >= 0) continue;
      const BankStepAudit& au = strings_[static_cast<std::size_t>(s)].s->bank().last_audit();
      dissipated += au.dissipated;
      ext_work += au.ext_work;
      gross += au.gross_work;
    }
    // B4's audits, in bank order.
    for (int b = 0; b < n_banks_; ++b) {
      const BankStepAudit& au = banks_[static_cast<std::size_t>(b)]->last_audit();
      dissipated += au.dissipated;
      ext_work += au.ext_work;
      gross += au.gross_work;
      high_band += au.element_dissipated;
    }
    // F5. The boundary terms, in string order, from each string's advanced state.
    for (int s = 0; s < n_strings_; ++s) boundary_audit(s, dissipated, damper, gross, ext_work);
  }
  // X6 (apply_phase's steps 7-11, its statements as they are there). 1. Actual end-of-step solver-port
  //    flows (a string port's with its advanced v_b), but for the ports outside the live set (live_end).
  for (const int p : lists_.ports) f_end_[static_cast<std::size_t>(p)] = end_flow(p);
  // The solve's prediction against the actual end flows, phi + Yc e_S against f_end (rounding level).
  if constexpr (Audit) {
    double worst = 0.0;
    for (int p = 0; p < n_ports_; ++p) {
      double pred = phi_[static_cast<std::size_t>(p)];
      for (int q = 0; q < n_ports_; ++q) pred = fmadd(Yc(p, q), e_S_[static_cast<std::size_t>(q)], pred);
      const double actual = f_end_[static_cast<std::size_t>(p)];
      const double scale = std::fmax(std::fabs(actual), std::fabs(phi_[static_cast<std::size_t>(p)]));
      if (scale > 0.0) worst = std::fmax(worst, std::fabs(actual - pred) / scale);
    }
    audit_.prediction_error = worst;
  }
  // 2. Junctions: a spring-damper's extension x+ = x + T fbar_rel and its damper's T c fbar^2; a rigid
  //    join's work, T lambda fbar_rel, the audit's constraint_work.
  [[maybe_unused]] double constraint_work = 0.0;
  for (int j = 0; j < n_junctions_; ++j) {
    JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
    const double frel1 = row_dot(js.first, js.count, f_end_);
    const double fbar = 0.5 * (frel_[static_cast<std::size_t>(j)] + frel1);
    if (js.kind == JunctionKind::spring_damper) {
      js.x = fmadd(T_, fbar, js.x);
      if constexpr (Audit) dissipated = fmadd(T_ * js.c * fbar, fbar, dissipated);
    } else if constexpr (Audit) {
      constraint_work = fmadd(T_ * lambda_[static_cast<std::size_t>(j)], fbar, constraint_work);
    }
  }
  // 3. The live contacts' tails, serially (the overview's departure): the compression advances with the
  //    actual flows, d+ = d + (T/2)(rate + rate+), consistent with the banks bit for bit; the force
  //    history moves on; audited (every contact then), the law's and the actual dissipation, in contact
  //    order.
  [[maybe_unused]] double contact_diss = 0.0;
  [[maybe_unused]] double contact_actual = 0.0;
  [[maybe_unused]] double contact_actual_min = 0.0;
  for (const int c : lists_.contacts) {
    ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    const double rate0 = row_dot(cs.first, cs.count, f_start_);
    const double rate1 = row_dot(cs.first, cs.count, f_end_);
    const double dd = 0.5 * T_ * (rate0 + rate1);
    const double F = F_[static_cast<std::size_t>(c)];
    if constexpr (Audit) {
      const double d1 = cs.d + dd;
      const ContactLaw::Eval ev = cs.law.eval(cs.d, d1, T_);
      contact_diss = fmadd(ev.phi - ev.fe, d1 - cs.d, contact_diss);
      const double w = (F - ev.fe) * (d1 - cs.d);
      contact_actual += w;
      // min_num, not std::fmin, as in step(): GCC made the two copies' zeros differ (fp.hpp).
      contact_actual_min = c == 0 ? w : min_num(contact_actual_min, w);
    }
    cs.d += dd;
    cs.F_prev2 = cs.F_prev;
    cs.F_prev = F;
    cs.state.force = F;
    cs.state.compression = cs.d;
    cs.state.rate = rate1;
  }
  //    The contacts outside the live set, and what the next sample's set rests on (cluster_live.hpp).
  if (watches_rows()) live_end();
  // 4. The known efforts are spent: their rows cleared for the next sample (the overview's departure:
  //    here, as in step(), not by the free pass that reads them).
  clear_known_efforts();
  // 5. The audit, the laws' contact dissipation counted in `dissipated`.
  if constexpr (Audit) {
    audit_.dissipated = dissipated + contact_diss;
    audit_.contact_dissipated = contact_diss;
    audit_.contact_actual_dissipated = contact_actual;
    audit_.contact_actual_dissipated_min = contact_actual_min;
    audit_.ext_work = ext_work;
    audit_.constraint_work = constraint_work;
    audit_.gross_work = gross;
    audit_.high_band_dissipated = high_band;
    audit_.damper_dissipated = damper;
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::job_fold_groups() noexcept BDSM_NONBLOCKING {
  // substep_commit's fold (step()'s phase 9), after every group's commit: the books in group order onto
  // the audit X6 assigned, and one Newton failure of the step if any group failed and the host's own
  // last solve counted none.
  bool failed = false;
  [[maybe_unused]] bool booked = n_contacts_ > 0;  // X6 booked the host-rate contacts' least work
  for (int gi = 0; gi < n_groups_; ++gi) {
    const SubstepBooks& books = plan_.group(gi).books;
    if constexpr (Audit) substep_book(books, booked);
    failed = failed || books.failed;
  }
  if (failed && newton_failures_ == job_failures0_) ++newton_failures_;
}

template <class T>
template <bool Audit>
void Cluster<T>::job_tick() noexcept BDSM_NONBLOCKING {
  // X7 (step()'s phase 10): every kControlPeriod-th prepared sample, the sleep decisions, after every
  // part has moved; a bank that falls asleep reports its whole energy, booked as dissipation.
  if (++tick_ >= kControlPeriod) {
    tick_ = 0;
    double discarded = 0.0;
    for (int b = 0; b < n_banks_; ++b) discarded += banks_[static_cast<std::size_t>(b)]->control_tick();
    for (int s = 0; s < n_strings_; ++s)
      if (strings_[static_cast<std::size_t>(s)].sub < 0)  // a group string's bank is its fast cluster's
        discarded += strings_[static_cast<std::size_t>(s)].s->bank().control_tick();
    if constexpr (Audit) audit_.dissipated += discarded;
  }
}

// ===========================================================================================================
// Per sample: the units (any participant; each touches its own row's strings, string, bank, range or group)
// ===========================================================================================================

template <class T>
template <JobPhase K>
void Cluster<T>::job_unit(void* ctx, std::uint32_t unit, int /*participant*/) noexcept BDSM_NONBLOCKING {
  // A unit of phase K (the overview's table), with the running job's Audit: participant 0 wrote it
  // before publishing the job, and a worker reads it after its claim (rt/job.hpp's rules R1 and R7).
  Cluster& c = *static_cast<Cluster*>(ctx);
  const int u = static_cast<int>(unit);
  if constexpr (K == JobPhase::free) {
    if (c.job_audit_)
      c.template unit_free<true>(u);
    else
      c.template unit_free<false>(u);
  } else if constexpr (K == JobPhase::apply) {
    if (c.job_audit_)
      c.template unit_apply<true>(u);
    else
      c.template unit_apply<false>(u);
  } else if constexpr (K == JobPhase::advance) {
    if (c.job_audit_)
      c.template unit_advance<true>(u);
    else
      c.template unit_advance<false>(u);
  } else if constexpr (K == JobPhase::free_ports) {
    if (c.job_audit_)
      c.template unit_free_ports<true>(u);
    else
      c.template unit_free_ports<false>(u);
  } else if constexpr (K == JobPhase::free_folds) {
    c.unit_free_folds(u);
  } else if constexpr (K == JobPhase::apply_strings) {
    if (c.job_audit_)
      c.template unit_apply_strings<true>(u);
    else
      c.template unit_apply_strings<false>(u);
  } else if constexpr (K == JobPhase::apply_modes) {
    c.unit_apply_modes(u);
  } else if constexpr (K == JobPhase::apply_ports) {
    c.unit_apply_ports(u);
  } else if constexpr (K == JobPhase::group_begin) {
    if (c.job_audit_)
      c.template unit_group_begin<true>(u);
    else
      c.template unit_group_begin<false>(u);
  } else if constexpr (K == JobPhase::group_run) {
    if (c.job_audit_)
      c.template unit_group_run<true>(u);
    else
      c.template unit_group_run<false>(u);
  } else {
    if (c.job_audit_)
      c.template unit_group_commit<true>(u);
    else
      c.template unit_group_commit<false>(u);
  }
}

// -- The strings' units (job_plan.hpp's "Pieces" and "The strings form") ------------------------------------

template <class T>
typename Cluster<T>::RunSlot Cluster<T>::sub_run(int run, int first,
                                                 int count) const noexcept BDSM_NONBLOCKING {
  // Strings first .. first + count - 1 sit on consecutive segments of their run from the run's first
  // segment on: the run's slot narrowed to them. Its port count and its engaged count stay the run's, so its
  // kernels are the very instantiations the whole run takes (run_free and run_apply choose the dashpot path
  // by the run's count), and segment by segment the same bits.
  RunSlot r = runs_[static_cast<std::size_t>(run)];
  r.first_segment += first - r.first_string;
  r.first_string = first;
  r.count = count;
  return r;
}

template <class T>
template <bool Audit>
void Cluster<T>::run_terms(const RunSlot& r) noexcept BDSM_NONBLOCKING {
  // The segments in one pass of the run's kernel, the dashpot path by the whole run's count, as run_free
  // takes it; the caller's chain follows, since each R0 is final once its segment is done.
  const StringSlot* const slots = &strings_[static_cast<std::size_t>(r.first_string)];
  typename StringLayout<T>::NoCallback none;
  auto dash_of = [slots](int i) noexcept BDSM_NONBLOCKING { return slots[i].dash_port; };
  if (r.engaged > 0)
    run_free_with<Audit, true>(r, run_efforts(r.first_string), none, dash_of);
  else
    run_free_with<Audit, false>(r, run_efforts(r.first_string), none, dash_of);
}

template <class T>
void Cluster<T>::string_terms(int s) noexcept BDSM_NONBLOCKING {
  // Its bank's free pass with its interior known efforts (the beta slot zero), then its hybrid terms with the
  // dashpot the step runs.
  const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
  double* ext = &str_ext_[static_cast<std::size_t>(s) * kMaxBankPorts];
  ext[ss.s->beta_port()] = 0.0;
  ss.s->bank().free_pass(ext);
  ss.s->hybrid_free_with(ss.dash_port,
                         ss.dash_port >= 0 ? dslots_[static_cast<std::size_t>(s)].dash : nullptr);
}

template <class T>
template <bool Audit>
void Cluster<T>::unit_free(int u) noexcept BDSM_NONBLOCKING {
  // R1. The kinds stand in the table in this order (ClusterPlan::lay_tables).
  const PlanTask t = plan_.task(JobTable::free, u);
  const auto i = static_cast<std::size_t>(t.index);
  switch (t.kind) {
    case TaskKind::row:
      row_free<Audit>(t.index);
      break;
    case TaskKind::bank:  // a whole host bank, with its known efforts, as free_phase's step 1 runs it
      banks_[i]->free_pass(&bank_ext_[bank_row(t.index)]);
      break;
    case TaskKind::bank_range: {  // a split bank's modes' part of that pass (R1b's port ranges finish it)
      const PlanRange& r = plan_.mode_range(t.index);
      banks_[static_cast<std::size_t>(r.part)]->free_modes_generic(r.begin, r.end,
                                                                   &bank_ext_[bank_row(r.part)]);
      break;
    }
    case TaskKind::string:  // a string of a row in the strings form: its R0 waits for the row's fold (R1c)
      if (strings_[i].run >= 0)
        run_terms<Audit>(sub_run(strings_[i].run, t.index, 1));
      else
        string_terms(t.index);
      break;
    case TaskKind::string_range:
      split_free_modes<Audit>(plan_.string_mode_range(t.index));
      break;
    case TaskKind::group:
      break;  // never: the groups have a table of their own
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::row_free(int u) noexcept BDSM_NONBLOCKING {
  // A row's (or rowless) unit in the row form: its pieces in string order, each string's free terms as
  // free_phase's step 2 makes them, and the row's R0H chain, R0H = sum_s w_s R0_s from +0 in string order
  // (ADR-0003 2.2), in a local stored once at the end: the arithmetic of add_free_reaction's chain in R0H_
  // itself, without a store per string into a line other rows' units store to. A rowless unit's chain is
  // never stored (its strings load no row).
  double r0h = 0.0;
  const std::span<const PlanPiece> pieces = plan_.pieces(u);
  for (const PlanPiece& pc : pieces) {
    const StringSlot* const slots = &strings_[static_cast<std::size_t>(pc.first)];
    // A run piece's segments, or a per-bank string's bank; a sub-stepped string's R0^(K) stands since
    // substep_begin set it (its group moves its modes).
    if (pc.kind == PieceKind::run)
      run_terms<Audit>(sub_run(pc.run, pc.first, pc.count));
    else if (pc.kind == PieceKind::string)
      string_terms(pc.first);
    for (int i = 0; i < pc.count; ++i) r0h = fmadd(slots[i].w, slots[i].bd->R0, r0h);
  }
  // The row's chain, stored once at its row as its strings name it now (a host update may renumber
  // rows: their strings stay together, so the unit's strings still share one row).
  if (plan_.unit(u).row >= 0 && !pieces.empty())
    R0H_[static_cast<std::size_t>(strings_[static_cast<std::size_t>(pieces.front().first)].hidx)] = r0h;
}

template <class T>
template <bool Audit>
void Cluster<T>::unit_free_ports(int u) noexcept BDSM_NONBLOCKING {
  // R1b: a port range's free flows over every mode: a split bank's (then its elements), or a split string's.
  const PlanTask t = plan_.task(JobTable::free_ports, u);
  if (t.kind == TaskKind::string_range) {
    split_free_ports<Audit>(plan_.string_port_range(t.index));
    return;
  }
  const PlanRange& r = plan_.port_range(t.index);
  banks_[static_cast<std::size_t>(r.part)]->free_ports_generic(r.begin, r.end, &bank_ext_[bank_row(r.part)]);
}

template <class T>
void Cluster<T>::unit_free_folds(int u) noexcept BDSM_NONBLOCKING {
  // R1c: a row in the strings form, its pieces one string each, in string order: a split string's hybrid
  // terms first (its flow sums are R1b's; a unit string made its own in R1), then every string's R0, a
  // sub-stepped string's R0^(K) included, onto the row's R0H chain: row_free's chain, whole, on the one unit
  // that holds the row. A split string on no row has its terms made here and chains nothing.
  const int row_unit = plan_.task(JobTable::folds, u).index;
  const std::span<const PlanPiece> pieces = plan_.pieces(row_unit);
  double r0h = 0.0;
  for (const PlanPiece& pc : pieces) {
    if (plan_.string(pc.first).role == StringRole::split) split_free_terms(pc.first);
    const StringSlot& ss = strings_[static_cast<std::size_t>(pc.first)];
    r0h = fmadd(ss.w, ss.bd->R0, r0h);
  }
  // Stored once, at the row its strings name now (row_free).
  if (plan_.unit(row_unit).row >= 0)
    R0H_[static_cast<std::size_t>(strings_[static_cast<std::size_t>(pieces.front().first)].hidx)] = r0h;
}

template <class T>
template <bool Audit>
void Cluster<T>::unit_apply(int u) noexcept BDSM_NONBLOCKING {
  // R3: apply_phase's step 3 for the unit's strings, in string order, with step()'s own functions. Each
  // reaction chains -w Rbar onto its row's board effort, which X3 started from the scattered e_S; the unit
  // holds the row's strings alone, so the chain runs whole, in string order. The table lists every row unit,
  // in order: unit u is row unit u.
  if (plan_.unit(u).strings) {
    // The strings form: the dashpot efforts and reactions alone, and a split string's efforts row for the
    // units of its apply. No mode moves before R4s; nothing a reaction reads (its free terms, its interior
    // efforts, its boundary's change) is written by another string's modal pass, so making every reaction
    // first gives the row form's bits.
    for (const PlanPiece& pc : plan_.pieces(u)) {
      if (pc.kind == PieceKind::substep) {
        (void)string_reaction_step<false>(pc.first);  // its group moves its modes (substep_commit)
        continue;
      }
      const double delta = string_reaction_step(pc.first);
      if (plan_.string(pc.first).role == StringRole::split) split_keep_efforts(pc.first, delta);
    }
    return;
  }
  // The row form: a run piece through run_apply on its sub-range (its engaged dashpots' efforts, then the
  // run's kernel, whose delta_of is string_reaction_step), a per-bank string's reaction and modal pass, a
  // sub-stepped string's reaction.
  for (const PlanPiece& pc : plan_.pieces(u)) {
    switch (pc.kind) {
      case PieceKind::run:
        run_apply<Audit>(sub_run(pc.run, pc.first, pc.count));
        break;
      case PieceKind::string: {
        const double delta = string_reaction_step(pc.first);
        strings_[static_cast<std::size_t>(pc.first)].s->template apply_modes<Audit>(
            &str_eff_[static_cast<std::size_t>(pc.first) * kMaxBankPorts], delta);
        break;
      }
      case PieceKind::substep:
        (void)string_reaction_step<false>(pc.first);  // its group moves its modes (substep_commit)
        break;
    }
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::unit_apply_strings(int u) noexcept BDSM_NONBLOCKING {
  // R4s: the modal passes alone, from what R3 left: the interior efforts' row, the dashpot's in it, and the
  // boundary's change delta, the same function of the same host deltas as R3's reaction took.
  const PlanTask t = plan_.task(JobTable::strings, u);
  if (t.kind == TaskKind::string_range) {
    split_apply_modes<Audit>(plan_.string_mode_range(t.index));
    return;
  }
  const StringSlot& ss = strings_[static_cast<std::size_t>(t.index)];
  const double delta = string_delta(ss);
  if (ss.run >= 0)
    run_apply_with<Audit>(sub_run(ss.run, t.index, 1),
                          [delta](int) noexcept BDSM_NONBLOCKING { return delta; });
  else
    ss.s->template apply_modes<Audit>(&str_eff_[static_cast<std::size_t>(t.index) * kMaxBankPorts], delta);
}

template <class T>
template <bool Audit>
void Cluster<T>::unit_advance(int u) noexcept BDSM_NONBLOCKING {
  // R5. A split string's port range ends its modal pass, over the v+ R4s stored: it reads no boundary, and
  // the advance reads no flow of the string's own, so both belong to one phase.
  const PlanTask t = plan_.task(JobTable::advance, u);
  if (t.kind == TaskKind::string_range) {
    split_apply_ports<Audit>(plan_.string_port_range(t.index));
    return;
  }
  // A row unit: apply_phase's step 6 for its strings, without the audit (F5 folds it): each boundary onto
  // its host's actual end flow, which B4 made; an unattached string keeps its boundary velocity.
  for (const PlanPiece& pc : plan_.pieces(t.index))
    for (int s = pc.first; s < pc.first + pc.count; ++s) {
      StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      const double vb1 = ss.hidx >= 0
                             ? ss.w * banks_[static_cast<std::size_t>(ss.host)]->flow_end(ss.host_port)
                             : ss.bd->v_b;
      CBString<T>::advance(*ss.bd, vb1);
    }
}

// -- A split string's units (job_plan.hpp's "A split string") -----------------------------------------------
// The six parts of its step, each in the range form of the path prepare() chose for it: a run string's
// segment units (string_layout.hpp's "The range form"), a per-bank string's fused ones, of one to four bank
// ports, or the generic ones a board takes (modal_bank.hpp's two range forms). Each unit writes its own modes
// or ports of one string and reads what the phase before stored. The string-wide parts, its terms and its
// efforts, belong to its row's folds.

template <class T>
template <class F>
void Cluster<T>::with_ports(int ports, F&& f) noexcept BDSM_NONBLOCKING {
  static_assert(ModalBank<T>::kMaxBlockPorts == 4, "a port count for every fused kernel");
  switch (ports) {
    case 1:
      f(std::integral_constant<int, 1>{});
      break;
    case 2:
      f(std::integral_constant<int, 2>{});
      break;
    case 3:
      f(std::integral_constant<int, 3>{});
      break;
    default:
      f(std::integral_constant<int, 4>{});
      break;
  }
}

template <class T>
void Cluster<T>::clear_split_betas() noexcept BDSM_NONBLOCKING {
  // Once per string, at its first mode range. The other paths' units never read the slot (a run's row holds
  // the interior ports alone; the fused form's port range that holds beta clears it).
  for (int r = 0; r < plan_.string_mode_ranges(); ++r) {
    const PlanRange& x = plan_.string_mode_range(r);
    const StringSlot& ss = strings_[static_cast<std::size_t>(x.part)];
    if (x.begin == 0 && ss.run < 0 && ss.pi >= ModalBank<T>::kMaxBlockPorts)
      str_ext_[static_cast<std::size_t>(x.part) * kMaxBankPorts + static_cast<std::size_t>(ss.pi)] = 0.0;
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::split_free_modes(const PlanRange& r) noexcept BDSM_NONBLOCKING {
  // The range's free increments with the known efforts' term. An audited pass is split too, in full: a run's
  // precomputed sums are a plain step's.
  const StringSlot& ss = strings_[static_cast<std::size_t>(r.part)];
  const double* const ext = &str_ext_[static_cast<std::size_t>(r.part) * kMaxBankPorts];
  if (ss.run >= 0) {
    StringLayout<T>& layout = *runs_[static_cast<std::size_t>(ss.run)].layout;
    const int seg = segment_of(ss, r.part);
    const double* const xr = run_efforts(r.part);
    with_ports(ss.pi + 1, [&layout, &r, seg, xr](auto p) noexcept BDSM_NONBLOCKING {
      layout.template segment_free_modes<decltype(p)::value, Audit>(seg, r.begin, r.end, xr);
    });
  } else if (ss.pi < ModalBank<T>::kMaxBlockPorts) {
    ModalBank<T>& bank = ss.s->bank();
    with_ports(ss.pi + 1, [&bank, &r, ext, nx = ss.pi](auto p) noexcept BDSM_NONBLOCKING {
      bank.template free_modes_range<decltype(p)::value>(r.begin, r.end, ext, nx);
    });
  } else {
    ss.s->bank().free_modes_generic(r.begin, r.end, ext);
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::split_free_ports(const PlanRange& r) noexcept BDSM_NONBLOCKING {
  // The range's free flow sums over every mode, and its ports' rows.
  const StringSlot& ss = strings_[static_cast<std::size_t>(r.part)];
  double* const ext = &str_ext_[static_cast<std::size_t>(r.part) * kMaxBankPorts];
  if (ss.run >= 0) {
    StringLayout<T>& layout = *runs_[static_cast<std::size_t>(ss.run)].layout;
    const int seg = segment_of(ss, r.part);
    const double* const xr = run_efforts(r.part);
    with_ports(ss.pi + 1, [&layout, &r, seg, xr](auto p) noexcept BDSM_NONBLOCKING {
      layout.template segment_free_ports<decltype(p)::value, Audit>(seg, r.begin, r.end, xr);
    });
  } else if (ss.pi < ModalBank<T>::kMaxBlockPorts) {
    ModalBank<T>& bank = ss.s->bank();
    with_ports(ss.pi + 1, [&bank, &r, ext, nx = ss.pi](auto p) noexcept BDSM_NONBLOCKING {
      bank.template free_ports_range<decltype(p)::value>(r.begin, r.end, ext, nx);
    });
  } else {
    ss.s->bank().free_ports_generic(r.begin, r.end, ext);
  }
}

template <class T>
void Cluster<T>::split_free_terms(int s) noexcept BDSM_NONBLOCKING {
  // The hybrid relation's R0 and interior flows from the string's rows, the dashpot the step runs among them.
  const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
  if (ss.run >= 0) {
    StringLayout<T>& layout = *runs_[static_cast<std::size_t>(ss.run)].layout;
    const int seg = segment_of(ss, s);
    with_ports(ss.pi + 1, [&layout, seg, dash = ss.dash_port](auto p) noexcept BDSM_NONBLOCKING {
      layout.template segment_free_terms<decltype(p)::value>(seg, dash);
    });
  } else {
    ss.s->hybrid_free_with(ss.dash_port,
                           ss.dash_port >= 0 ? dslots_[static_cast<std::size_t>(s)].dash : nullptr);
  }
}

template <class T>
void Cluster<T>::split_keep_efforts(int s, double delta) noexcept BDSM_NONBLOCKING {
  // The interior efforts and beta's -delta / T, once per step, before any unit of the apply reads them. The
  // bank's form keeps them for its generic units too: a string bank's sleep is locked, so the quiet test a
  // board's apply_ranges_begin adds has nothing to mark.
  const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
  const double* const eff = &str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts];
  if (ss.run >= 0) {
    StringLayout<T>& layout = *runs_[static_cast<std::size_t>(ss.run)].layout;
    const int seg = segment_of(ss, s);
    with_ports(ss.pi + 1, [&layout, seg, eff, delta](auto p) noexcept BDSM_NONBLOCKING {
      layout.template segment_apply_efforts<decltype(p)::value>(seg, eff, delta);
    });
  } else {
    ss.s->keep_efforts(eff, delta);
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::split_apply_modes(const PlanRange& r) noexcept BDSM_NONBLOCKING {
  // The range's update from the kept efforts. Audited, the string's first range runs its whole pass, the end
  // flows and the audit in it, and the others nothing: its dissipation is one chain in mode order. The first
  // two forms do so themselves; the generic one has no audited form, so it is the string's own apply here.
  const StringSlot& ss = strings_[static_cast<std::size_t>(r.part)];
  if (ss.run >= 0) {
    StringLayout<T>& layout = *runs_[static_cast<std::size_t>(ss.run)].layout;
    const int seg = segment_of(ss, r.part);
    with_ports(ss.pi + 1, [&layout, &r, seg](auto p) noexcept BDSM_NONBLOCKING {
      layout.template segment_apply_modes<decltype(p)::value, Audit>(seg, r.begin, r.end);
    });
  } else if (ss.pi < ModalBank<T>::kMaxBlockPorts) {
    ModalBank<T>& bank = ss.s->bank();
    with_ports(ss.pi + 1, [&bank, &r](auto p) noexcept BDSM_NONBLOCKING {
      bank.template apply_modes_range<decltype(p)::value, Audit>(r.begin, r.end);
    });
  } else if constexpr (Audit) {
    if (r.begin == 0)
      ss.s->template apply_modes<true>(&str_eff_[static_cast<std::size_t>(r.part) * kMaxBankPorts],
                                       string_delta(ss));
  } else {
    ss.s->bank().apply_modes_generic(r.begin, r.end);
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::split_apply_ports(const PlanRange& r) noexcept BDSM_NONBLOCKING {
  // The range's end flows over every mode's v+ (a run's also its next free sums). Audited: nothing, R4s ran
  // the whole pass.
  const StringSlot& ss = strings_[static_cast<std::size_t>(r.part)];
  if (ss.run >= 0) {
    StringLayout<T>& layout = *runs_[static_cast<std::size_t>(ss.run)].layout;
    const int seg = segment_of(ss, r.part);
    with_ports(ss.pi + 1, [&layout, &r, seg](auto p) noexcept BDSM_NONBLOCKING {
      layout.template segment_apply_ports<decltype(p)::value, Audit>(seg, r.begin, r.end);
    });
  } else if (ss.pi < ModalBank<T>::kMaxBlockPorts) {
    ModalBank<T>& bank = ss.s->bank();
    with_ports(ss.pi + 1, [&bank, &r](auto p) noexcept BDSM_NONBLOCKING {
      bank.template apply_ports_range<decltype(p)::value, Audit>(r.begin, r.end);
    });
  } else if constexpr (!Audit) {
    ss.s->bank().apply_ports_generic(r.begin, r.end);
  }
}

// -- A split bank's units in B4 (job_plan.hpp's "A split bank"; ModalBank's generic range form) -------------
// Each writes its own range of one bank and reads what the phase before it stored: B4b's port ranges the v+
// B4a's stored (as R1b's the increments R1's stored, above), and every unit the bank's rows, which no unit of
// its phase writes (the known efforts' row until X6 clears it; the solved efforts the driver kept).

template <class T>
void Cluster<T>::unit_apply_modes(int u) noexcept BDSM_NONBLOCKING {
  // B4a: the mode range's solved efforts' term and state update (the efforts kept by job_banks).
  const PlanRange& r = plan_.mode_range(u);
  banks_[static_cast<std::size_t>(r.part)]->apply_modes_generic(r.begin, r.end);
}

template <class T>
void Cluster<T>::unit_apply_ports(int u) noexcept BDSM_NONBLOCKING {
  // B4b: the port range's end flows over every mode's v+, then its elements.
  const PlanRange& r = plan_.port_range(u);
  banks_[static_cast<std::size_t>(r.part)]->apply_ports_generic(r.begin, r.end);
}

// -- A sub-stepped group's units (job_plan.hpp's "The groups' units") ---------------------------------------
// Each steps its own group (the bodies are cluster_substep.hpp's): its fast cluster inline (no nested job),
// its strings' tables and host-rate records, its place in the plan. What it reads of the host stands still
// in its phase: the effort rows of its strings (G0), the solve's deltas and the strings' boundaries (the
// runs), the boundaries R5 advanced (G6). The driver calls the same functions for a group no phase opens for.

template <class T>
template <bool Audit>
void Cluster<T>::unit_group_begin(int u) noexcept BDSM_NONBLOCKING {
  substep_begin_group<Audit>(*groups_[static_cast<std::size_t>(u)]);
}

template <class T>
template <bool Audit>
void Cluster<T>::unit_group_run(int u) noexcept BDSM_NONBLOCKING {
  if (!plan_.group(u).run) return;  // not marked in this pass: nothing to do
  SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(u)];
  // The flows the pass judged the group at: the same function of the same deltas (job_judge).
  double v[SubstepGroup<T>::kMaxStrings];
  substep_flows(g, v);
  substep_run<Audit>(g, v);
}

template <class T>
template <bool Audit>
void Cluster<T>::unit_group_commit(int u) noexcept BDSM_NONBLOCKING {
  // The books start from zeros at every commit (substep_commit_group writes the fields it has).
  SubstepBooks books;
  substep_commit_group<Audit>(*groups_[static_cast<std::size_t>(u)], books);
  plan_.group(u).books = books;
}

}  // namespace bdsm
