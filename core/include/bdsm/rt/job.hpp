#pragma once
// -- Runtime / JobPlan: a sub-block of several solver clusters, run alike by any number of threads ----------
// OBJECT:    a job plan: an engine's solver clusters, each a sample loop (its driver) whose phases are
//            tables of independent units, plus sub-block units (claimable drivers, trailing units
//            that read a cluster's captured samples, whole-sub-block steps); and the job protocol's
//            job side, by which 1 to P participants (participant 0, the audio thread, and up to
//            P - 1 workers) run one facade sub-block of it as one job.
// INVARIANT: a job's results are the serial order's, bit for bit, at every participant count,
//            assignment and timing; each unit runs exactly once per phase instance (a sample-scope
//            unit's parts once each, all on its holder); a participant claims only in its own job,
//            so a straggler claims nothing (R4); run() returns only once every unit of the job is
//            complete; no participant waits on one that waits on it (R8-R8c); the job functions are
//            nonblocking (BDSM_NONBLOCKING) and allocate nothing.
// ENFORCED:  structural: the plan is fixed between inits (R2: every phase's unit set is the plan's); a
//            claim is a ticket that an older job's cannot win (sync.hpp); a refusal at plan time: init
//            refuses a spec that breaks its rules, R8c's order among them; static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests (clang 20+); test: test_protocol.cpp (the plan's
//            refusals, the serial twin's bits under every policy and cap, R9, R12, the counts' wrap,
//            rebinding, the misuse fuzz: each named below where its rule is), test_pool.cpp (the test
//            pool: the serial twin's bits with SpinWait up to the cores and ParkWait at every P, the elastic
//            controls and the straggler, the claim order, the real-time checks), test_mutants.cpp with
//            the protocol mutants M7, M8, M9, M14, M22a and M22b (scripts/mutants: each must fail), and
//            tests/embedded/firmware_job.cpp (the Cortex-M7's SerialSync job; embedded_job_host runs
//            it on the host). That a unit function writes only its own rows is its contract, a
//            convention the job code cannot check; so is R11, one caller per executor.
// SEE:       ADR-0003 2.1-2.4 (bit for bit, and the invariants kept), 4.9 (trailing units), 5.2 (the
//            protocol; its amendment of 2026-12-14, several clusters in one job; its protocol note of
//            2026-12-19: tickets, JobCall, quiesce, R1, the claim order, end after the last capture),
//            5.4 (late and absent workers), 5.7 (the Cortex-M7); sync.hpp (the words, the tickets and
//            the wait policies); executor.hpp (who calls the job function); the P3 plan,
//            artifacts/m3/p3/P3-plan.md (gitignored), for R1-R12 as first written.
//
// The job plan: the job protocol's job side (ADR-0003 5.2, its amendment of 2026-12-14 and its
// protocol note of 2026-12-19; 5.4; the P3 plan, P3.2; read-protocol.md 3.4-3.13, the gitignored
// reading artifacts/m3/p3/read-protocol.md that the plan was built from).
//
// What a job is. A job runs one facade sub-block of several solver clusters at once: the engine facade
// (Engine::process, engine/engine.hpp) splits each audio block at its events and control ticks into
// sub-blocks of 1 to kControlPeriod samples. A solver cluster is a coupled system the engine solves sample by
// sample (a piano's strings, bridge and board; a drum; a wind voice), and an engine may advance several in
// one block. The job lets P participants share that work: participant 0 is the caller, the audio thread, and
// participants 1 .. P - 1 are an executor's workers (executor.hpp). Whoever runs what, and whenever they
// arrive, the results are the serial order's, bit for bit (ADR-0003 2.1's "Level 0"). A solver cluster runs
// its samples so (junctions/job_plan.hpp, cluster_job.hpp: a plan of that one cluster; multi_cluster_job.hpp:
// of several); so do the tests' synthetic jobs (job_fixture.hpp) and the M7's job smoke (firmware_job.cpp).
//
// The plan, fixed when it is built (init) and immutable until the next init, holds:
// - per-sample clusters, each with a driver: its sample loop, written as a step function that runs
//   the cluster's serial work and names the phase that follows (or the sample's end). Cluster 0 is
//   the main one: participant 0 drives it, so the solver stays on the audio thread (5.4). Any other
//   cluster's driver is a sub-block unit some participant claims;
// - per cluster, unit tables (each unit owns rows of its cluster, disjoint within its table) and
//   phase kinds (a table and the function that runs one of its units). A unit is claimed per phase
//   instance (phase scope), or once per sample by the phase that opens its table in that sample and
//   held through the table's continuing phases there (sample scope, 5.2 item 4's rows);
// - sub-block units in plan order, each claimed once per job (sub-block scope): plain ones {fn(ctx, n), ctx},
//   the claimable drivers, and trailing units, which read their cluster's captures sample by sample (a
//   capture: what a cluster copies out at each sample for its one-way outputs, such as the high-band
//   drives or the board's mode velocities, into a ring over the job's samples; ADR-0003 4.9).
// The protocol's words, carved from the arena at init: a claim word per unit; per cluster a release
// word (the driver's open phase as a ticket, kind end closing it), a captured word, and a completion
// count per participant; per job the sub-block units' counts per participant and the progress word.
// (A ticket is generation | phase instance | kind in one 64-bit integer: sync.hpp.)
//
// A driver's sample. drive(c) runs cluster c's samples. Per sample it calls the step function stage
// by stage, and opens each phase a stage names:
//
//   step                                   what it does, and why
//   k = step(ctx, s, stage, p)             the stage's serial work (solves, folds, reductions); it
//                                          names the next phase kind k, or kSampleEnd
//   admit(...)                             the plan's bounds; a phase beyond them runs on the driver
//                                          alone, unpublished, and is reported (last_fault())
//   release = (g, ++instance, k)           a release store: the step's writes reach the units (R7)
//   work_phase until none is passed over   the driver claims every unit still unclaimed (R6)
//   wait until sum(c) - base == expected   the counts' acquire loads: every unit's writes reach the
//                                          driver (R7) before its next stage reads them
//   after the sample                       captured = (g, s + 1, 0): a release store that publishes
//                                          the sample's captures to the trailing units
//   after the job's last sample            release = end(g): only now (R5)
//
// One job, start to end:
//
//   who            what                                                     words it writes
//   participant 0  run(): R10, the caps and R12 checked; the job's inputs   (the inputs, faults)
//                  and faults written; the sub-block counts' baseline
//   the executor   publishes generation g; calls fn on each participant     the descriptor
//   participant 0  caller(): drive(0), the main cluster's samples            release, captured,
//                                                                            claims, counts
//   each worker    worker(): claims the units of every open phase of g      claims, counts
//                  (R4); holding nothing, one sub-block unit at a time: a
//                  driver (drive(c)), a trailing unit (trail(j)), a plain one
//   participant 0  caller(), after its driver: every sub-block unit left,    claims, sub-block
//                  drivers first (R8c); then the wait for every sub-block    counts
//                  count; then mix() in plan order
//   each worker    closed() (R5): it leaves, and restores its own floating-  -
//                  point control (R9)
//   participant 0  run() returns; last_fault() reports the drivers' faults  -
//
// Counts and baselines. A driver waits for "every unit of every phase opened so far" as
// sum(c) - base == expected: the sum of its cluster's completion counts over participants 0 .. P - 1, minus
// the same sum taken before the cluster's first phase opened (base), equals the units of the phases it has
// opened (expected). Counts are never reset (sync.hpp: one per owner, each stored with release), so a
// baseline is needed; and the cap may change between jobs, so the sum runs over this job's participants only:
// participants above a smaller cap keep the counts their earlier jobs left, never summed. Every count is
// still when a baseline is taken: the previous job ended with every unit complete, a straggler claims
// nothing, and no unit of the cluster can be claimed in this job before its first phase opens. The difference
// is taken in 32-bit unsigned arithmetic, so the counts' wrap at 2^32 changes nothing. Participant 0 waits
// for the sub-block units the same way, from a baseline run() takes before the job is published (a worker may
// finish a sub-block unit before participant 0 enters fn).
//
// The sample scope. A sample-scope table's units are claimed by its opening phase (role claims) and
// held by their claimants through the table's continuing phases (role continues) in that sample: in
// a continuing phase each holder runs its own units' parts (run_held), and nobody else can, so a
// unit's parts in one sample all run on one participant (5.2 item 4: a row's phases never split
// between participants). A hold ends when the driver captures the sample; while it holds units, a
// participant works only for that cluster (R8a) and does not leave the job.
//
// Sub-block units and the claim order (the protocol note's follow-up A). A unit that waits (a driver, which
// waits for its phases' counts; a trailing unit, which waits for its cluster's captures) could deadlock two
// participants that each wait on the other. The claim order, R8-R8c below, rules that out. Phase units never
// wait, so a participant holds at most one unit that waits; a driver always progresses (it claims its own
// phase's units, R6), so its captures do; and no two participants wait on each other. Without these rules,
// two claimed drivers could each take the other's trailing unit and wait forever, and participant 0 could
// take a trailing unit before anyone drives its cluster: a hang under SpinWait, and under SerialSync a silent
// read of an empty capture ring (the protocol mutants M22b and M22a, scripts/mutants).
//
// The end of a job (5.2 item 6). Participant 0 drives the main cluster, then claims every sub-block
// unit still unclaimed, drivers first, coming back for any its policy made it pass over, then waits
// until every sub-block unit is counted, then mixes their outputs in plan order. So when its fn
// returns every unit of the job is complete, and run() may return. A worker leaves once the job is
// closed for it (closed(): it holds nothing, every cluster's release word is at end or a newer
// generation, every sub-block unit is claimed); a straggler finds it closed at once.
//
// Exactness: the plan's functions do all the arithmetic, and none is templated on the wait policy,
// so every instantiation (SpinWait, SerialSync, the pools' and the tests' policies) runs the same
// machine code for it (2.4 item 7). Units of one phase own disjoint rows and are independent, so
// which participant runs which, and in what order, changes no bit; every reduction runs serially in
// a driver's step, in its source order.
// (ADR-0003 2.4 item 7: every thread runs the same compiled kernels.)
//
// The rules (the P3 plan's R1-R12), each kept where the code below names it:
//
//   rule  what                                                   where the code keeps it
//   R1    before its first claim a participant reads only the   participate(); the job's inputs are
//         validated descriptor, immutable plan data, the        read in drive(), trail() and
//         protocol's words and the preference maps              run_subblock(), after a claim
//   R2    every phase's unit set is fixed by the plan           init(), fill(); validate(): rows
//                                                               disjoint within a table
//   R3    the preference maps are relaxed atomics               set_preference(), for_each_candidate()
//   R4    a claim only in a phase whose release word carries    worker(), trail():
//         the participant's generation                          first_ticket(g) <= r < end_ticket(g)
//   R5    every wait leaves on a newer generation or on end,    closed(), which a worker waiting for
//         so end is released only after the job's last capture  work leaves on; drive(): end last
//   R6    a driver claims its open phase's unclaimed units      drive(): work_phase until none is
//         before it waits                                       passed over
//   R7    data moves only along release and acquire pairs on    the release, captured and count
//         the protocol's words                                  words; JobSlots' generation
//   R8    a unit that waits on a driver is never claimed by     drive(): driving_, and no sub-block
//         that driver's participant before its loop ends        claim inside it
//   R8a   a participant holding a unit that waits (a driver,    worker(); drive() and trail() work
//         a trailing unit, or sample-scope units) claims only   only for their own cluster
//         its own cluster's phase units until it ends, never
//         a sub-block unit
//   R8b   a trailing unit is claimable only by a participant    claim_subblock(), caller():
//         holding nothing, once its driver is claimed or done   driver_claimed()
//         (the main cluster's from the start)
//   R8c   participant 0, after its driver, takes the sub-block  caller(), serial(); validate()
//         units left, drivers first, and the plan puts each     refuses a trailing unit before its
//         driver before its trailing units (checked at init)    driver
//   R9    fp_control is loaded at a worker's first claim and    enter_fp(), leave_fp()
//         its own restored at exit
//   R10   a job never crosses a control tick                    run(), checked at entry
//   R11   one caller per executor                               a convention: nothing checks it
//   R12   fn never calls run                                    run(): refused before any write
//
// R5 in this code: a trailing unit waits for its own capture and does not leave on end, so releasing
// end one capture early would change nothing a test sees (the independent check planted that defect
// and found it equivalent: PROGRESS.md, P3.2); the order is kept as R5 states it.
//
// Refusals (Status; a refused call changes nothing): init refuses a spec that breaks the plan's
// rules (invalid_argument: a null function, the claim order, rows repeated in a table, a bound
// exceeded) or does not fit the arena (out_of_memory); set_preference refuses a map that is not a
// permutation of the table's units (a row map missing or repeating a row); run refuses a job that
// crosses a tick or a cap outside 1 .. the bound and the executor's maximum (invalid_argument),
// runs nothing unbound or unbuilt (not_ready), refuses a call from inside one of its own jobs (R12,
// not_ready) before it writes anything, and passes on the executor's refusals; a driver step that
// breaks the plan's bounds is no refusal (the job runs, the same at every participant count) and is
// reported by last_fault(). bind and init quiesce the bound executor first; debug builds then refuse
// (not_ready) if a worker is still inside fn: a rebinding that its executor's quiesce did not wait
// for.
//
// One participant (SerialSync). Under SerialSync participant 0 runs the whole job alone, in serial
// order (Participant::serial): the main driver, then the claimable drivers, then the other sub-block
// units, each in plan order, each phase's units in the order of the cap-1 preference map; it touches
// no protocol word. The serial twin the tests compare against is this path.
//
// The Cortex-M7 (BDSM_EMBEDDED) binds SerialSync only: no 64-bit word is carved or touched there.
//
// Not here: the units' and drivers' work (the plan's functions: the cluster's own job, P3.3); the
// pools (executor.hpp, tests/cpp/test_pool.hpp); a participant descheduled while it holds a claimed
// unit, which stalls that sample (for a sub-block unit, the job) until it runs again (ADR-0003 5.2,
// "what the protocol cannot absorb"; the stall detector and the adaptive cap come with the real
// pools, P6).

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsm::rt {

/// True in the Cortex-M7 build (BDSM_EMBEDDED): the plan then carves and touches none of the
/// protocol's words and binds SerialSync only.
#if defined(BDSM_EMBEDDED)
inline constexpr bool kEmbeddedBuild = true;
#else
inline constexpr bool kEmbeddedBuild = false;
#endif

// ===========================================================================================================
// The plan's functions (never templated on a wait policy)
// ===========================================================================================================
// The work itself: the owner of a plan (a cluster's job, cluster_job.hpp; the tests' synthetic job)
// writes these, and the job code calls them. None is templated on the wait policy, so every
// policy runs the same machine code for them (the overview's exactness). Each is nonblocking, and
// may run on any participant's thread, so none may hold state bound to one thread.

/// Runs unit `unit` of a phase (its part, for a continuing phase of a sample-scope table) on
/// `participant`, which may use per-participant scratch. Writes only the unit's own rows.
/// Called once per phase instance whose table holds the unit; a unit's index is its place in its
/// table (UnitSpec's order).
using UnitFn = void (*)(void* ctx, std::uint32_t unit, int participant) noexcept BDSM_NONBLOCKING;
/// A driver's step: runs the serial work of `stage` (0, 1, ... within the sample) of `sample` and
/// returns the phase kind to open next (an index into its cluster's phases), or kSampleEnd. After
/// the phase's count is complete the driver calls it again with stage + 1. A pass count that depends
/// on the data is a step that returns the pass's kind again until its serial reduction says stop.
/// It runs on the driver's participant only (participant 0 for the main cluster), so the reductions
/// in it run whole on one thread, in source order (ADR-0003 2.2).
using DriverStepFn = int (*)(void* ctx, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING;
/// A plain sub-block unit: steps its cluster, which synchronizes with no other, `samples` samples.
/// (Also the type of a unit's mix, which participant 0 calls with the job's samples.)
using SubBlockFn = void (*)(void* ctx, int samples, int participant) noexcept BDSM_NONBLOCKING;
/// A trailing unit's sample: reads its cluster's capture of `sample`, in sample order.
/// Called once per sample of the job, each once the driver has published that sample's capture.
using TrailFn = void (*)(void* ctx, int sample, int participant) noexcept BDSM_NONBLOCKING;

/// What a driver's step returns to end its sample.
inline constexpr int kSampleEnd = -1;

/// How a table's units are claimed (sync.hpp has the tickets).
enum class ClaimScope : std::uint8_t {
  phase,   ///< claimed in every phase instance that uses the table
  sample,  ///< claimed by the table's opening phase, held through its continuing phases in the sample
};
/// What a phase does with its table's units.
enum class PhaseRole : std::uint8_t {
  claims,     ///< claims the table's units (a sample-scope table has exactly one such phase)
  continues,  ///< a sample-scope table's later phase: each holder runs its units' parts
};
/// The three kinds of sub-block unit, each claimed once per job.
enum class SubBlockKind : std::uint8_t {
  plain,    ///< fn steps a cluster that synchronizes with no other, the job's samples at once
  driver,   ///< a claimable driver: the sample loop of a cluster other than the main one
  trailing  ///< reads one cluster's captures sample by sample (trail), behind its driver
};

// ===========================================================================================================
// The spec an owner builds a plan from
// ===========================================================================================================
// Plain data the owner fills and init() checks and copies (it keeps no pointer into the spec, only
// the ctx pointers and the functions). Everything named by index is checked: a bad one is
// invalid_argument.

/// The rows of its cluster a unit owns in its phase, [row_begin, row_end): it reads and writes them
/// and no other unit of its table names them.
/// (The job code never reads the rows: init checks them, R2's disjoint writes, and keeps them as
/// the plan's record.)
struct UnitSpec {
  std::uint32_t row_begin = 0;  ///< the first row the unit owns
  std::uint32_t row_end = 0;    ///< one past its last; row_begin == row_end: no row (an idle unit)
};
/// A table of units and how they are claimed.
struct TableSpec {
  ClaimScope scope = ClaimScope::phase;  ///< phase or sample scope
  std::span<const UnitSpec> units;       ///< its units, by index; rows disjoint within the table
};
/// A phase kind of a cluster: the table whose units it runs, and the function that runs one.
struct PhaseSpec {
  std::uint32_t table = 0;  ///< an index into its cluster's tables
  UnitFn fn = nullptr;      ///< runs one unit (or a held unit's part); not null
  void* ctx = nullptr;      ///< fn's context
  /// claims, or continues (only on a sample-scope table, which exactly one claims phase opens).
  PhaseRole role = PhaseRole::claims;
};
/// One per-sample solver cluster: its driver's step, its tables and its phase kinds.
struct ClusterSpec {
  DriverStepFn step = nullptr;  ///< the driver's step; not null
  void* ctx = nullptr;          ///< step's context
  std::uint32_t rows = 0;       ///< the cluster's rows; every unit's rows lie within them
  /// The most phases its step opens in one sample (the data-dependent passes at their most); bounds
  /// the phase instances a job opens (the ticket's 14 bits). A sample that opens more runs the
  /// excess on the driver alone and the job reports invalid_argument, through last_fault() (run()
  /// still returns ok). 1 .. JobPlan::kMaxPhasesPerSample.
  std::uint32_t max_phases_per_sample = 1;
  std::span<const TableSpec> tables;  ///< at most kMaxSampleTables of them of sample scope
  std::span<const PhaseSpec> phases;  ///< a phase's ticket kind is its index here
};
/// One sub-block unit, claimed once per job.
struct SubBlockSpec {
  SubBlockKind kind = SubBlockKind::plain;  ///< plain, driver or trailing
  std::uint32_t cluster = 0;  ///< driver: 1 .. clusters - 1; trailing: the cluster it reads; plain: unused
  SubBlockFn fn = nullptr;    ///< plain
  TrailFn trail = nullptr;    ///< trailing
  void* ctx = nullptr;        ///< fn's, trail's and mix's context (a driver's is its cluster's)
  /// Optional, plain and trailing units: participant 0 mixes the unit's output for the job's samples
  /// (into the job's output, say), every unit's in plan order once all of them are complete, before
  /// run() returns (5.2's amendment: Level 0, bit for bit, whoever ran the units). A driver's mix is
  /// ignored.
  SubBlockFn mix = nullptr;
};
/// The whole plan: the clusters, the sub-block units, and the participant bound.
struct JobSpec {
  int max_participants = 1;                 ///< the participant bound the words are sized for
  std::span<const ClusterSpec> clusters;    ///< [0]: the main cluster, which participant 0 drives
  std::span<const SubBlockSpec> subblocks;  ///< in plan order (R8c)
};

// ===========================================================================================================
// The job plan
// ===========================================================================================================

/// Tests' access to a plan's protocol words (defined by tests only, as ClusterTestAccess is:
/// tests/cpp/job_fixture.hpp): its completion counts seeded and read (their 2^32 wrap), and its
/// words printed in a watchdog's report. JobPlan befriends it.
struct JobPlanTestAccess;

/// A job plan (the file comment): the plan's records and the protocol's words, carved from one arena
/// at init, and the binding to the executor its jobs run on.
///
/// Life cycle: init(arena, spec) (off the audio thread: the spec checked, the records and the words
/// carved); bind<Wait>(executor) (off the audio thread); then run(samples, P, sample_time) once per
/// sub-block on the audio thread, inside the executor's block, with set_preference between jobs at a
/// tick; quiesce() or the destructor at teardown (off the audio thread); unbind() lets the executor
/// go first, and reset() forgets the plan too, so its arena may be freed or carved again. The plan
/// owns no memory: its records and words are views of the arena, which must outlive it (or a
/// reset()), as must the executor (or an unbind()). Threads: init, bind, quiesce, unbind and reset
/// never run while run() runs; run and set_preference are the caller's (R11); the job function
/// (entry) runs on every participant.
class JobPlan {
 public:
  /// The sanity bound on JobSpec::max_participants (read-protocol 3.12; no compile-time cap below it).
  /// Nothing is sized at compile time by a smaller cap: the words are sized by the spec's bound at
  /// init, so a scene may use more participants than one 4-core cluster (ADR-0003 15, requirement
  /// 12).
  static constexpr int kMaxParticipants = 64;
  /// The bound on ClusterSpec::max_phases_per_sample: a job of kControlPeriod samples then opens
  /// fewer than kMaxInstance phase instances per cluster, so no ticket's instance overflows.
  /// (511: at most 511 x 32 = 16352 instances, numbered from 1, below end_ticket's 16383.)
  static constexpr std::uint32_t kMaxPhasesPerSample = (kMaxInstance - 1) / kControlPeriod;
  /// Sample-scope tables per cluster (the driver keeps one bit per table per sample).
  static constexpr std::uint32_t kMaxSampleTables = 64;
  /// Units per table, tables, phases, clusters and sub-block units, each at most this.
  /// (2^20: a sanity bound on each count; the plan's records hold 32-bit indices.)
  static constexpr std::size_t kMaxEntries = std::size_t{1} << 20U;

  /// Not ready and not bound: run() refuses until init and bind have succeeded.
  JobPlan() noexcept = default;
  /// Neither copyable nor movable: a job's participants hold its address (Job::ctx), and its records
  /// and words are views of one arena.
  JobPlan(const JobPlan&) = delete;
  JobPlan& operator=(const JobPlan&) = delete;
  JobPlan(JobPlan&&) = delete;
  JobPlan& operator=(JobPlan&&) = delete;
  /// Quiesces the bound executor: no straggler reads this plan after it (5.2's protocol note, 1(c)).
  /// The executor must outlive the plan (5.2: the executor outlives the engine).
  /// Blocking: off the audio thread.
  ~JobPlan() {
    if (executor_ != nullptr) executor_->quiesce();
  }

  // =========================================================================================================
  // Plan time: sizes, init, bind, quiesce, unbind, reset
  // =========================================================================================================

  /// What a plan's carving depends on: its counts (required_bytes(const Shape&)). A spec's own are
  /// shape(spec). An owner that must size its arena before it knows its spec passes the most of
  /// each count its specs can reach: the bytes never shrink as a count grows, so every spec within
  /// that shape fits. (A cluster carves at its init() the plan its every prepare() builds: its
  /// capacity bounds the counts. Cluster::prepare().)
  struct Shape {
    std::size_t clusters = 0;         ///< per-sample clusters (JobSpec::clusters)
    std::size_t tables = 0;           ///< unit tables, over every cluster
    std::size_t units = 0;            ///< units, over every table
    std::size_t phases = 0;           ///< phase kinds, over every cluster
    std::size_t subblocks = 0;        ///< sub-block units (JobSpec::subblocks)
    std::size_t max_table_units = 0;  ///< the units of the largest table
    std::size_t sample_units = 0;     ///< the most units one cluster's sample-scope tables hold together
    int max_participants = 1;         ///< the participant bound; outside 1 .. kMaxParticipants counted as 1
  };

  /// The counts spec carves by: its clusters, tables, units, phases and sub-block units, its largest
  /// table, its most sample-scope units of one cluster, and its participant bound. Plan time.
  [[nodiscard]] static constexpr Shape shape(const JobSpec& spec) noexcept {
    Shape s;
    s.max_participants = spec.max_participants;
    s.clusters = spec.clusters.size();
    s.subblocks = spec.subblocks.size();
    for (const ClusterSpec& c : spec.clusters) {
      s.tables += c.tables.size();
      s.phases += c.phases.size();
      std::size_t held = 0;
      for (const TableSpec& t : c.tables) {
        s.units += t.units.size();
        if (t.units.size() > s.max_table_units) s.max_table_units = t.units.size();
        if (t.scope == ClaimScope::sample) held += t.units.size();
      }
      if (held > s.sample_units) s.sample_units = held;
    }
    return s;
  }

  /// The bytes init carves for a spec of shape s, the arena's padding included: required_bytes(spec)
  /// is required_bytes(shape(spec)), and every term grows with its count, so a shape that bounds
  /// a spec's counts one by one sizes an arena that spec fits (test_protocol.cpp's "a plan sized by
  /// a shape that bounds its spec fits, and a shape's bytes never shrink as a count grows"). It
  /// does not guard against overflow: the counts are the caller's to bound (JobPlan::kMaxEntries
  /// each, as validate refuses past it). Plan time; allocates nothing.
  [[nodiscard]] static constexpr std::size_t required_bytes(const Shape& s) noexcept {
    const Sizes z = sizes(s);
    std::size_t b = Arena::bytes_for<Cluster>(z.clusters) + Arena::bytes_for<Table>(z.tables) +
                    Arena::bytes_for<Unit>(z.units) + Arena::bytes_for<Phase>(z.phases) +
                    Arena::bytes_for<SubBlock>(z.subblocks) +
                    Arena::bytes_for<std::atomic<std::uint32_t>>(z.map_words) +
                    Arena::bytes_for<std::uint8_t>(z.max_table_units) + Arena::bytes_for<Status>(z.clusters) +
                    Arena::bytes_for<Inputs>(1);
    if constexpr (!kEmbeddedBuild) {
      b += Arena::bytes_for<TicketWord>(z.units + z.subblocks) +
           2 * Arena::bytes_for<TicketWord>(z.clusters) +
           Arena::bytes_for<CountWord>(z.clusters * z.participants) +
           Arena::bytes_for<CountWord>(z.participants) + Arena::bytes_for<Progress>(1) +
           Arena::bytes_for<CountWord>(1) + Arena::bytes_for<HeldBlock>(z.participants * z.held_blocks);
    }
    return b;
  }

  /// The bytes init(spec) carves from its arena, the arena's padding included: those of its shape.
  /// Exactly: test_protocol.cpp's section "required_bytes is exact: one byte less is out_of_memory,
  /// and the plan is not ready". A spec that init would refuse is sized as best it can be (an
  /// invalid participant bound counts as one). Plan time; allocates nothing.
  [[nodiscard]] static constexpr std::size_t required_bytes(const JobSpec& spec) noexcept {
    return required_bytes(shape(spec));
  }

  /// Builds the plan from `spec`, checking it (the class comment's refusals; R8c's order among
  /// them: a trailing unit before its cluster's driver is refused), and carves the protocol's words,
  /// zeroed. A plan bound to an executor stays bound: init quiesces it first (debug builds refuse,
  /// not_ready, if a worker is still inside fn). The preference maps start as identity orders split
  /// into contiguous shares. On failure the plan is not ready (run refuses) until an init succeeds;
  /// a refused spec (invalid_argument) leaves the plan as it was.
  /// Plan time, off the audio thread, never while run() runs. Tests: test_protocol.cpp's "the plan
  /// builder refuses a spec that breaks the plan's rules, leaving a built plan as it was".
  Status init(Arena& arena, const JobSpec& spec) noexcept {
    // 1. No straggler may read the plan while it is rebuilt: quiesce the bound executor (debug
    //    builds refuse if a worker is still inside fn: an executor whose quiesce did not wait).
    if (!settle()) return Status::not_ready;
    // 2. Check the spec before anything is carved, so that a refused one leaves the plan as it was.
    const Status v = validate(spec);
    if (v != Status::ok) return v;
    // 3. Not ready from here until the plan is whole: a failure below leaves it unready.
    ready_ = false;
    const Sizes z = sizes(shape(spec));
    // 4. The records, the preference maps, set_preference's scratch, the faults and the inputs; then
    //    the protocol's words (none on the Cortex-M7). The arena zeroes every one, and a zeroed word
    //    is older than every ticket.
    clusters_ = arena.alloc<Cluster>(z.clusters);
    tables_ = arena.alloc<Table>(z.tables);
    units_ = arena.alloc<Unit>(z.units);
    phases_ = arena.alloc<Phase>(z.phases);
    subblocks_ = arena.alloc<SubBlock>(z.subblocks);
    maps_ = arena.alloc<std::atomic<std::uint32_t>>(z.map_words);
    scratch_ = arena.alloc<std::uint8_t>(z.max_table_units);
    faults_ = arena.alloc<Status>(z.clusters);
    const std::span<Inputs> inputs = arena.alloc<Inputs>(1);
    inputs_ = inputs.empty() ? nullptr : inputs.data();
    if constexpr (!kEmbeddedBuild) {
      claims_ = arena.alloc<TicketWord>(z.units + z.subblocks);
      release_ = arena.alloc<TicketWord>(z.clusters);
      captured_ = arena.alloc<TicketWord>(z.clusters);
      counts_ = arena.alloc<CountWord>(z.clusters * z.participants);
      subblock_counts_ = arena.alloc<CountWord>(z.participants);
      progress_ = arena.alloc<Progress>(1);
      inside_ = arena.alloc<CountWord>(1);
      held_ = arena.alloc<HeldBlock>(z.participants * z.held_blocks);
    }
    // 5. An arena too small fails an allocation (required_bytes says how much is needed): the plan
    //    stays unready.
    if (arena.failed()) return Status::out_of_memory;
    // 6. The spec copied into the records, the default maps set; ready.
    max_participants_ = spec.max_participants;
    held_blocks_ = z.held_blocks;
    fill(spec);
    ready_ = true;
    return Status::ok;
  }

  /// Off the audio thread: binds the executor jobs run on, with wait policy Wait (the pool's own: a
  /// pool exports using Wait = ..., as the test pool does; the plug-in's real-time pool
  /// static-asserts Wait::kRealtime). Quiesces the executor bound before (debug builds
  /// refuse, not_ready, if a worker is still inside fn after it) and zeroes the claim, release and
  /// captured words, since a new executor's generations start again. SerialSync needs an executor
  /// of one participant (invalid_argument otherwise). Unbuilt: not_ready. Never while run() runs.
  /// Tests: "a used plan bound to a fresh executor runs its twin's bits" (both cases); "rebinding
  /// while a worker is still inside fn is refused in debug builds".
  template <WaitPolicy Wait>
  Status bind(Executor& executor) noexcept {
    static_assert(!kEmbeddedBuild || Wait::kSerial, "the Cortex-M7 runs SerialSync only (ADR-0003 5.7)");
    // 1. The words must exist, and SerialSync's executor must run one participant.
    if (!ready_) return Status::not_ready;
    if (Wait::kSerial && executor.max_participants() != 1) return Status::invalid_argument;
    // 2. No worker of the executor bound before may be inside fn while the words are zeroed.
    if (!settle()) return Status::not_ready;
    // 3. A new executor's generations start again at 1, and words left at an older executor's
    //    tickets would refuse every claim: the first job would hang (the independent check planted
    //    that defect: PROGRESS.md, P3.2). SerialSync touches no word: nothing to zero.
    if constexpr (!Wait::kSerial) zero_words();
    // 4. The job function for this policy: one instantiation of entry per Wait.
    executor_ = &executor;
    fn_ = &JobPlan::entry<Wait>;
    serial_ = Wait::kSerial;
    return Status::ok;
  }

  /// Off the audio thread: the bound executor's quiesce() (teardown; before freeing what fn reads).
  /// Blocking; never while run() runs. Nothing to do when unbound.
  void quiesce() noexcept {
    if (executor_ != nullptr) executor_->quiesce();
  }

  /// Off the audio thread: the binding forgotten, after the bound executor's quiesce(), so the
  /// executor may go before the plan: run() refuses (not_ready) until the next bind. The plan stays
  /// built. Blocking; never while run() runs. Test: test_protocol.cpp's "unbind and reset forget the
  /// executor after its quiesce; reset reads nothing of the plan's arena".
  void unbind() noexcept {
    quiesce();
    executor_ = nullptr;
    fn_ = nullptr;
    serial_ = false;
  }

  /// Off the audio thread: the plan and its binding forgotten, after the bound executor's
  /// quiesce(), reading nothing of the arena the last init carved from: not ready and not bound, as
  /// a plan never built. The owner may then free that arena, or carve it again: a cluster's init()
  /// calls it first, since its caller may have freed or reset the arena the cluster's last init()
  /// carved, and init(), bind and settle() would read the words there (settle()'s debug check reads
  /// the inside count). Blocking; never while run() runs. Test: as unbind's.
  void reset() noexcept {
    unbind();
    ready_ = false;
    max_participants_ = 0;
    held_blocks_ = 0;
    last_fault_ = Status::ok;
    clusters_ = {};
    tables_ = {};
    units_ = {};
    phases_ = {};
    subblocks_ = {};
    maps_ = {};
    scratch_ = {};
    faults_ = {};
    inputs_ = nullptr;
    claims_ = {};
    release_ = {};
    captured_ = {};
    counts_ = {};
    subblock_counts_ = {};
    progress_ = {};
    inside_ = {};
    held_ = {};
  }

  // =========================================================================================================
  // Between jobs: the preference maps (5.4's LPT)
  // =========================================================================================================

  /// Table `table` of cluster `cluster`'s preference map for jobs of cap `cap` (LPT, 5.4): `order`
  /// a permutation of the table's units, participant p preferring order[starts[p] .. starts[p + 1]),
  /// with starts[0] = 0 <= ... <= starts[cap] = units. Called by participant 0 between jobs (at a
  /// tick, say); stragglers may read the map meanwhile, so it is relaxed atomics and a torn read only
  /// changes the order of a straggler's attempts (R3). Refused (invalid_argument, map unchanged):
  /// an index or cap out of range, a unit missing or repeated, starts out of order.
  /// (LPT: longest processing time first, the plan's balance of measured unit costs over the
  /// participants, ADR-0003 4.2 and 5.4: each participant first tries its own share, so in the usual
  /// case it claims its own units on lines nobody else touches.) Real-time safe; O(units + cap).
  /// Test: "preference maps: a map missing or repeating a unit is refused; a valid one sets the
  /// order".
  Status set_preference(std::uint32_t cluster, std::uint32_t table, int cap,
                        std::span<const std::uint32_t> order,
                        std::span<const std::uint32_t> starts) noexcept BDSM_NONBLOCKING {
    // 1. Refuse, changing nothing: the indices and the cap, the spans' sizes, the shares' ends and
    //    their order.
    if (!ready_ || cluster >= clusters_.size()) return Status::invalid_argument;
    const Cluster& cl = clusters_[cluster];
    if (table >= cl.tables || cap < 1 || cap > max_participants_) return Status::invalid_argument;
    const Table& tb = tables_[cl.first_table + table];
    const std::uint32_t n = tb.units;
    const auto ucap = static_cast<std::size_t>(cap);
    if (order.size() != n || starts.size() != ucap + 1) return Status::invalid_argument;
    if (starts[0] != 0 || starts[ucap] != n) return Status::invalid_argument;
    for (std::size_t p = 0; p < ucap; ++p) {
      if (starts[p] > starts[p + 1]) return Status::invalid_argument;
    }
    // 2. A permutation: every unit once, marked in scratch_ (participant 0's alone: no other thread
    //    touches it). A unit out of range or seen twice is refused; with n entries, none missing.
    for (std::uint32_t u = 0; u < n; ++u) scratch_[u] = 0;
    for (const std::uint32_t u : order) {
      if (u >= n || scratch_[u] != 0)
        return Status::invalid_argument;  // a unit repeated (so another missing)
      scratch_[u] = 1;
    }
    // 3. Stored relaxed (R3): a straggler may read the map meanwhile, and a torn read only changes
    //    the order of its attempts (for_each_candidate tries every unit after its share anyway).
    const MapView m = map(tb, cap);
    for (std::uint32_t i = 0; i < n; ++i) m.order[i].store(order[i], std::memory_order_relaxed);
    for (std::size_t p = 0; p <= ucap; ++p) m.starts[p].store(starts[p], std::memory_order_relaxed);
    return Status::ok;
  }

  /// Entry i of that map's order (tests and diagnostics); ~0 for an index out of range.
  /// Also ~0 for a bad cluster, table or cap, or an unbuilt plan.
  [[nodiscard]] std::uint32_t preference(std::uint32_t cluster, std::uint32_t table, int cap,
                                         std::uint32_t i) const noexcept {
    if (!ready_ || cluster >= clusters_.size() || table >= clusters_[cluster].tables || cap < 1 ||
        cap > max_participants_) {
      return ~std::uint32_t{0};
    }
    const Table& tb = tables_[clusters_[cluster].first_table + table];
    return i < tb.units ? map(tb, cap).order[i].load(std::memory_order_relaxed) : ~std::uint32_t{0};
  }

  /// The caller (the audio thread, inside a block): runs `samples` samples, starting at
  /// `sample_time`, as one job on the bound executor with `participants` participants at most.
  /// ok: the job ran. Refused, running nothing: unbuilt or unbound (not_ready); samples < 1 or
  /// crossing the next control tick, which R10 checks here (invalid_argument); participants outside
  /// 1 .. min(the plan's bound, the executor's maximum) (invalid_argument); a call from inside one of
  /// this plan's jobs, R12 (not_ready), refused before anything is written, since the job running
  /// reads the inputs and faults written here until it ends; whatever the executor refuses
  /// (Executor::run's list); a call the job function finds invalid (invalid_argument).
  ///
  /// Real-time safe (BDSM_NONBLOCKING; the executor's own run is too). It returns once every unit of
  /// the job is complete (the end-of-job rule), so the job's outputs are whole when it returns. Tests:
  /// test_protocol.cpp's "run refuses a job crossing a tick (R10), a cap out of range, or no
  /// executor; refusals change nothing", the two "R12 through the plan" cases, and the serial twin's
  /// bits in "the synthetic job gives its serial twin's bits with threads, every cap, every job".
  Status run(int samples, int participants, std::uint64_t sample_time) noexcept BDSM_NONBLOCKING {
    // 1. Unbuilt or unbound: nothing to run.
    if (!ready_ || executor_ == nullptr) return Status::not_ready;
    // 2. R10: the job ends at the next control tick at the latest, where the host's updates land,
    //    so a tick never falls inside a job (left_in_tick samples remain before it).
    const int left_in_tick = kControlPeriod - static_cast<int>(sample_time % kControlPeriod);
    if (samples < 1 || samples > left_in_tick) return Status::invalid_argument;  // R10
    // 3. The cap: within the plan's bound (the words are sized for it) and the executor's maximum.
    if (participants < 1 || participants > max_participants_ ||
        participants > executor_->max_participants()) {
      return Status::invalid_argument;
    }
    // 4. R12, before anything below is written: a job running now reads these inputs and faults
    //    until it ends (a nested call once erased a fault and hung at P = 2: PROGRESS.md, P3.2).
    if (running_) return Status::not_ready;  // R12: fn called run; refused before any write
    // 5. The job's inputs, which participants read only after a claim (R1), and its faults, cleared.
    inputs_->samples = samples;
    inputs_->entry_fault = Status::ok;
    for (Status& f : faults_) f = Status::ok;
    // 6. Threaded policies only (SerialSync has no words): the sub-block counts' baseline over this
    //    job's participants.
    if (!kEmbeddedBuild && !serial_) {
      // The sub-block counts' baseline, before the job is published: a worker may complete a
      // sub-block unit before participant 0 enters fn. Every count is still now: the previous job
      // ended with every unit complete, and a straggler claims nothing.
      std::uint32_t base = 0;
      for (int q = 0; q < participants; ++q) {
        base += subblock_counts_[static_cast<std::size_t>(q)].count.load(std::memory_order_acquire);
      }
      inputs_->subblock_base = base;
    }
    // 7. The job: the executor publishes it and calls the job function on every participant, and
    //    returns once participant 0's has returned. fp_control_copy() is the caller's control
    //    state, which each worker loads at its first claim (R9). running_ is R12's flag.
    running_ = true;
    const Status s = executor_->run(Job{fn_, this, JobKind::step, fp_control_copy()}, participants);
    running_ = false;
    // 8. The executor's refusal, or participant 0's (an invalid call: nothing ran); else the job
    //    ran whole, and the drivers' faults become last_fault() (each is invalid_argument).
    if (s != Status::ok) return s;
    if (inputs_->entry_fault != Status::ok) return inputs_->entry_fault;  // nothing ran
    last_fault_ = Status::ok;
    for (const Status f : faults_) {
      if (f != Status::ok) last_fault_ = f;
    }
    return Status::ok;
  }

  // =========================================================================================================
  // State
  // =========================================================================================================

  /// For the last job that ran: invalid_argument if a driver's step broke the plan's bounds (a phase
  /// beyond its cluster's kinds or its max_phases_per_sample, a sample-scope table opened twice in a
  /// sample or continued unopened), else ok. The job still ran whole: a phase beyond the kinds ends
  /// the sample, and the others run on the driver alone, unpublished, the same at every participant
  /// count.
  /// A refused run() leaves it as it was. Test: "a driver step beyond its phase bound runs alone, the
  /// same at P = 1 and in serial, and is reported".
  [[nodiscard]] Status last_fault() const noexcept { return last_fault_; }

  /// init has succeeded: the plan's records and words exist.
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// bind has succeeded: jobs have an executor and a job function.
  [[nodiscard]] bool bound() const noexcept { return executor_ != nullptr; }
  /// The spec's participant bound (0 before the first successful init).
  [[nodiscard]] int max_participants() const noexcept { return max_participants_; }

 private:
  /// Seeds and reads the counts, prints the words (tests only: the declaration above).
  friend struct JobPlanTestAccess;
  /// One participant's part in one job (below the class).
  template <WaitPolicy Wait>
  class Participant;

  // =========================================================================================================
  // The plan's records, flattened from the spec
  // =========================================================================================================
  // The plan, flattened (immutable between inits: read by any participant at any time, R1).
  // A cluster's tables, a table's units and a cluster's phases are contiguous runs of the arrays
  // below, named by their first index and count. Some fields are the plan's record only, kept from
  // the spec and read by no job code (each says so).

  /// One cluster: its driver's step, and where its tables and phases lie.
  struct Cluster {
    DriverStepFn step;  ///< the driver's step (ClusterSpec::step)
    void* ctx;          ///< its context
    /// The cluster's rows (the record only), and its max_phases_per_sample, which admit() enforces.
    std::uint32_t rows, max_phases;
    /// Its tables are tables_[first_table, first_table + tables); its phase kinds are
    /// phases_[first_phase, first_phase + phases), kind k at first_phase + k.
    std::uint32_t first_table, tables, first_phase, phases;
    std::int32_t driver;  ///< its driver among the sub-block units; -1 for the main cluster
    /// The most units one participant can hold here: its sample tables' units (the record only;
    /// sizes() sizes the held blocks from the same sum).
    std::uint32_t held;
  };
  /// One table: its units and its preference maps.
  struct Table {
    /// Its cluster (the record only); its units, claims_[first_unit, first_unit + units); and the
    /// first word of its maps in maps_ (map()).
    std::uint32_t cluster, first_unit, units, first_map;
    ClaimScope scope;          ///< phase or sample scope
    std::uint32_t sample_bit;  ///< sample scope: the table's bit in its driver's per-sample mask
  };
  /// One unit: its cluster and rows (the record only: the job code uses only the units' count).
  struct Unit {
    std::uint32_t cluster, row_begin, row_end;  ///< as UnitSpec, and the cluster it belongs to
  };
  /// One phase kind: its table (an index into tables_) and the function that runs one unit.
  struct Phase {
    std::uint32_t cluster, table;  ///< its cluster (the record only); its table, in tables_
    UnitFn fn;                     ///< runs one unit, or a held unit's part
    void* ctx;                     ///< fn's context
    PhaseRole role;                ///< claims, or continues
  };
  /// One sub-block unit, as SubBlockSpec (a driver's mix dropped).
  struct SubBlock {
    SubBlockKind kind;      ///< plain, driver or trailing
    std::uint32_t cluster;  ///< a driver's or a trailing unit's cluster
    SubBlockFn fn;          ///< plain
    TrailFn trail;          ///< trailing
    void* ctx;              ///< fn's, trail's and mix's context
    SubBlockFn mix;         ///< participant 0's mix after the job's units, or null
  };
  /// Written by participant 0 between jobs, read by participant 0 and, after a claim, by workers (R1).
  /// The job's inputs, in a granule of their own. A worker sees what run() wrote through the
  /// descriptor's publication (JobSlots: release and acquire on the generation).
  struct alignas(kSharingGranule) Inputs {
    int samples;                  ///< the job's samples, 1 .. kControlPeriod (R10)
    std::uint32_t subblock_base;  ///< the sub-block counts' sum over this job's cap, before the job
    Status entry_fault;           ///< participant 0's call refused by the job function: nothing ran
  };
  // A participant's held units (sample scope), in granules of its own: written by it alone.
  /// Unit indices per granule: 32.
  static constexpr std::uint32_t kHeldPerBlock = kSharingGranule / sizeof(std::uint32_t);
  /// One granule of a participant's held units (indices among all units, as in claims_).
  struct alignas(kSharingGranule) HeldBlock {
    std::array<std::uint32_t, kHeldPerBlock> unit;  ///< the held units, in claim order
  };
  /// A table's preference map for one cap: order (a permutation of its units) and starts (cap + 1
  /// share bounds into order), relaxed atomics (R3).
  struct MapView {
    std::span<std::atomic<std::uint32_t>> order, starts;
  };
  /// What a spec needs carved: every count init allocates by.
  struct Sizes {
    /// Records, and the participant bound (an invalid bound counts as 1, so that required_bytes of
    /// a spec init refuses is still defined).
    std::size_t clusters = 0, tables = 0, units = 0, phases = 0, subblocks = 0, participants = 0;
    /// Map words (per table, per cap 1 .. bound: units + bound + 1 words), the largest table (the
    /// scratch), and held blocks per participant (the most sample-scope units of one cluster).
    std::size_t map_words = 0, max_table_units = 0, held_blocks = 0;
  };

  // -- Building: sizes, the checks, the copy ----------------------------------------------------------------

  /// The counts a plan of shape s needs carved (required_bytes and init use the same).
  /// Each table's maps take participants (units + participants + 1) words (map()), so the maps of
  /// every table together take participants units + tables participants (participants + 1).
  [[nodiscard]] static constexpr Sizes sizes(const Shape& s) noexcept {
    Sizes z;
    const int pm = s.max_participants;
    z.participants = pm >= 1 && pm <= kMaxParticipants ? static_cast<std::size_t>(pm) : 1;
    z.clusters = s.clusters;
    z.tables = s.tables;
    z.units = s.units;
    z.phases = s.phases;
    z.subblocks = s.subblocks;
    z.map_words = z.participants * s.units + s.tables * z.participants * (z.participants + 1);
    z.max_table_units = s.max_table_units;
    z.held_blocks = (s.sample_units + kHeldPerBlock - 1) / kHeldPerBlock;
    return z;
  }

  /// The spec's checks (init's refusals). Nothing is carved before they pass.
  /// Every refusal is invalid_argument: the participant bound; the counts' sanity bounds; per cluster
  /// its step, its phase budget (the ticket's instance limit) and its kinds (the ticket's kind
  /// field); per table its units' rows (within the cluster, disjoint: R2) and its scope, and for a
  /// sample-scope table exactly one opening phase; per phase its function, table and role (continues
  /// only on a sample-scope table); then the sub-block units: one driver per claimable cluster, each
  /// unit's function, and each trailing unit after its cluster's driver (R8c). An enum value outside
  /// its enumerators (a cast) is refused too. Plan time; the row check costs O(units^2) per table.
  /// Test: "the plan builder refuses a spec that breaks the plan's rules, leaving a built plan as it
  /// was" (a section per rule).
  [[nodiscard]] static Status validate(const JobSpec& spec) noexcept {
    // 1. The participant bound (the words are sized for it) and the counts' sanity bounds.
    if (spec.max_participants < 1 || spec.max_participants > kMaxParticipants)
      return Status::invalid_argument;
    if (spec.clusters.size() > kMaxEntries || spec.subblocks.size() > kMaxEntries)
      return Status::invalid_argument;
    // 2. Each cluster: a step, a phase budget within the ticket's instance limit, kinds within the
    //    ticket's kind field (62 phase kinds), then its tables and phases.
    for (const ClusterSpec& c : spec.clusters) {
      if (c.step == nullptr) return Status::invalid_argument;  // a null hook
      if (c.max_phases_per_sample < 1 || c.max_phases_per_sample > kMaxPhasesPerSample) {
        return Status::invalid_argument;  // the ticket's instance limit
      }
      if (c.phases.size() > kMaxPhaseKinds || c.tables.size() > kMaxEntries) return Status::invalid_argument;
      std::size_t sample_tables = 0;
      // 3. Each table: its units' rows within the cluster and disjoint, so that the units of a phase
      //    write disjoint rows and are independent (R2); a sample-scope table opened by exactly one
      //    phase, so that each unit has one holder per sample.
      for (std::size_t t = 0; t < c.tables.size(); ++t) {
        const TableSpec& tb = c.tables[t];
        if (tb.units.size() > kMaxEntries) return Status::invalid_argument;
        if (tb.scope != ClaimScope::phase && tb.scope != ClaimScope::sample) return Status::invalid_argument;
        for (std::size_t i = 0; i < tb.units.size(); ++i) {
          const UnitSpec& a = tb.units[i];
          if (a.row_begin > a.row_end || a.row_end > c.rows) return Status::invalid_argument;
          if (a.row_begin == a.row_end) continue;  // a unit that owns no row (an idle group's) overlaps none
          for (std::size_t j = 0; j < i; ++j) {    // a row two units of one table own (R2: disjoint writes)
            const UnitSpec& b = tb.units[j];
            if (a.row_begin < b.row_end && b.row_begin < a.row_end) return Status::invalid_argument;
          }
        }
        if (tb.scope == ClaimScope::sample) {
          ++sample_tables;
          std::size_t openers = 0;
          for (const PhaseSpec& ph : c.phases) {
            if (ph.table == t && ph.role == PhaseRole::claims) ++openers;
          }
          if (openers != 1) return Status::invalid_argument;  // one opening phase per sample-scope table
        }
      }
      // (The driver keeps one bit per sample-scope table in a 64-bit mask: admit().)
      if (sample_tables > kMaxSampleTables) return Status::invalid_argument;
      // 4. Each phase: a function, a table in range, a role; continues only on a sample-scope table
      //    (a phase-scope table's units are not held between phases).
      for (const PhaseSpec& ph : c.phases) {
        if (ph.fn == nullptr || ph.table >= c.tables.size()) return Status::invalid_argument;
        if (ph.role != PhaseRole::claims && ph.role != PhaseRole::continues) return Status::invalid_argument;
        if (ph.role == PhaseRole::continues && c.tables[ph.table].scope != ClaimScope::sample) {
          return Status::invalid_argument;
        }
      }
    }
    // 5. Sub-block units: each claimable cluster's one driver, and each trailing unit after its
    //    cluster's driver in plan order (R8c; the main cluster's driver is participant 0's from the
    //    start). With the order checked here, participant 0 alone (SerialSync, or every worker
    //    absent) runs each driver before the trailing units that read its captures (the mutant M22a
    //    removes the check).
    const std::size_t clusters = spec.clusters.size();
    for (std::size_t c = 1; c < clusters; ++c) {
      std::size_t drivers = 0;
      for (const SubBlockSpec& sb : spec.subblocks) {
        if (sb.kind == SubBlockKind::driver && sb.cluster == c) ++drivers;
      }
      if (drivers != 1) return Status::invalid_argument;
    }
    for (std::size_t j = 0; j < spec.subblocks.size(); ++j) {
      const SubBlockSpec& sb = spec.subblocks[j];
      switch (sb.kind) {
        case SubBlockKind::plain:
          if (sb.fn == nullptr) return Status::invalid_argument;
          break;
        case SubBlockKind::driver:
          if (sb.cluster == 0 || sb.cluster >= clusters) return Status::invalid_argument;
          break;
        case SubBlockKind::trailing: {
          if (sb.trail == nullptr || sb.cluster >= clusters) return Status::invalid_argument;
          if (sb.cluster == 0) break;
          bool driver_before = false;
          for (std::size_t i = 0; i < j; ++i) {
            const SubBlockSpec& d = spec.subblocks[i];
            if (d.kind == SubBlockKind::driver && d.cluster == sb.cluster) driver_before = true;
          }
          if (!driver_before) return Status::invalid_argument;  // a trailing unit before its driver
          break;
        }
        default:
          return Status::invalid_argument;
      }
    }
    return Status::ok;
  }

  /// Copies the validated spec into the carved plan and sets the default preference maps.
  /// Each cluster's tables, units and phases go to the next places of their arrays (the runs the
  /// records name); its sample-scope tables are numbered 0, 1, ... (their bits in the driver's
  /// per-sample mask); every table gets a map for every cap 1 .. the bound, the identity order in
  /// contiguous shares (participant p's share of n units is [n p / cap, n (p + 1) / cap)); each
  /// claimable cluster gets its driver's index. Plan time, after validate and the carving.
  void fill(const JobSpec& spec) noexcept {
    std::uint32_t table = 0;
    std::uint32_t unit = 0;
    std::uint32_t phase = 0;
    std::uint32_t map_word = 0;
    const auto pm = static_cast<std::uint32_t>(max_participants_);
    for (std::size_t c = 0; c < spec.clusters.size(); ++c) {
      const ClusterSpec& cs = spec.clusters[c];
      const auto ci = static_cast<std::uint32_t>(c);
      Cluster& cl = clusters_[c];
      // The cluster's runs start where the last cluster's ended; driver -1 (participant 0's) until a
      // driver unit names this cluster below.
      cl = Cluster{cs.step, cs.ctx,
                   cs.rows, cs.max_phases_per_sample,
                   table,   static_cast<std::uint32_t>(cs.tables.size()),
                   phase,   static_cast<std::uint32_t>(cs.phases.size()),
                   -1,      0};
      std::uint32_t sample_bit = 0;
      for (const TableSpec& ts : cs.tables) {
        const auto n = static_cast<std::uint32_t>(ts.units.size());
        tables_[table] =
            Table{ci, unit, n, map_word, ts.scope, ts.scope == ClaimScope::sample ? sample_bit++ : 0};
        if (ts.scope == ClaimScope::sample) cl.held += n;
        for (const UnitSpec& us : ts.units) units_[unit++] = Unit{ci, us.row_begin, us.row_end};
        for (std::uint32_t cap = 1; cap <= pm; ++cap) {  // identity order, contiguous shares
          const MapView m = map(tables_[table], static_cast<int>(cap));
          for (std::uint32_t i = 0; i < n; ++i) m.order[i].store(i, std::memory_order_relaxed);
          for (std::uint32_t p = 0; p <= cap; ++p) {
            m.starts[p].store(static_cast<std::uint32_t>(std::uint64_t{n} * p / cap),
                              std::memory_order_relaxed);
          }
        }
        // This table's maps: one per cap, each a stride of n + bound + 1 words (map()).
        map_word += pm * (n + pm + 1);
        ++table;
      }
      // A phase's table index, local to its cluster, becomes an index into tables_.
      for (const PhaseSpec& ps : cs.phases) {
        phases_[phase++] = Phase{ci, cl.first_table + ps.table, ps.fn, ps.ctx, ps.role};
      }
    }
    // The sub-block units in plan order; a driver's mix is dropped (only plain and trailing units
    // have an output to mix), and each driver's index is recorded on its cluster.
    for (std::size_t j = 0; j < spec.subblocks.size(); ++j) {
      const SubBlockSpec& s = spec.subblocks[j];
      subblocks_[j] =
          SubBlock{s.kind, s.cluster, s.fn, s.trail, s.ctx, s.kind == SubBlockKind::driver ? nullptr : s.mix};
      if (s.kind == SubBlockKind::driver) clusters_[s.cluster].driver = static_cast<std::int32_t>(j);
    }
  }

  // -- Maps, binding and the words --------------------------------------------------------------------------

  /// Table tb's map for cap `cap`: order[units], then starts[cap + 1] (of a stride sized for the bound).
  /// Its words are maps_[first_map + (cap - 1) stride, ...), stride = units + bound + 1: a cap's
  /// starts use cap + 1 of the bound + 1 words it reserves.
  [[nodiscard]] MapView map(const Table& tb, int cap) const noexcept {
    const auto pm = static_cast<std::size_t>(max_participants_);
    const std::size_t stride = tb.units + pm + 1;
    const std::size_t base = tb.first_map + (static_cast<std::size_t>(cap) - 1) * stride;
    return MapView{maps_.subspan(base, tb.units),
                   maps_.subspan(base + tb.units, static_cast<std::size_t>(cap) + 1)};
  }

  /// Quiesces the bound executor; debug builds then check that no worker is inside fn (bind, init).
  /// True when the plan may be rebuilt or rebound. The debug check catches an executor whose
  /// quiesce did not wait for its workers (test: "rebinding while a worker is still inside fn is
  /// refused in debug builds"); release builds trust quiesce. Off the audio thread (it blocks).
  [[nodiscard]] bool settle() noexcept {
    if (executor_ != nullptr) executor_->quiesce();
#if !defined(NDEBUG) && !defined(BDSM_EMBEDDED)
    // The acquire pairs with a worker's release as it leaves fn (participate()).
    if (!inside_.empty() && inside_[0].count.load(std::memory_order_acquire) != 0) return false;
#endif
    return true;
  }

  /// A new executor's generations start again: older tickets must not refuse its claims. (None on
  /// the Cortex-M7, whose SerialSync touches no word.)
  /// The claim, release and captured words back to zero, older than every ticket. The counts are
  /// left as they are: they are compared from per-job baselines and never need resetting. Relaxed
  /// stores: no worker is inside fn (settle() ran first), and the next job's publication orders them.
  void zero_words() noexcept {
#if !defined(BDSM_EMBEDDED)
    for (TicketWord& w : claims_) w.ticket.store(0, std::memory_order_relaxed);
    for (TicketWord& w : release_) w.ticket.store(0, std::memory_order_relaxed);
    for (TicketWord& w : captured_) w.ticket.store(0, std::memory_order_relaxed);
#endif
  }

  /// The plan's progress word (sync.hpp, Progress), which parking policies sleep on.
  [[nodiscard]] Progress& progress() noexcept { return progress_[0]; }

  // -- The job function -------------------------------------------------------------------------------------

  /// The JobFn every executor runs: one instantiation per wait policy.
  /// bind stores &entry<Wait> as the plan's job function; Job::ctx is the plan. A null context runs
  /// nothing. Called on every participant, the caller included.
  template <WaitPolicy Wait>
  static void entry(const JobCall& call) noexcept BDSM_NONBLOCKING {
    if (call.ctx != nullptr) static_cast<JobPlan*>(call.ctx)->participate<Wait>(call);
  }

  /// One participant's part: the call checked, then participant 0's role (serial() or caller()) or a
  /// worker's (worker()). Defined after Participant, below.
  template <WaitPolicy Wait>
  void participate(const JobCall& call) noexcept BDSM_NONBLOCKING;

  // =========================================================================================================
  // The data members
  // =========================================================================================================

  // -- The plan (immutable between inits, R1), carved from the arena ----------------------------------------
  std::span<Cluster> clusters_;  ///< per cluster; [0] the main one
  std::span<Table> tables_;      ///< every cluster's tables, cluster by cluster
  /// Every table's units, table by table (the record; their count places the sub-block claims).
  std::span<Unit> units_;
  std::span<Phase> phases_;                     ///< every cluster's phase kinds, cluster by cluster
  std::span<SubBlock> subblocks_;               ///< the sub-block units, in plan order
  std::span<std::atomic<std::uint32_t>> maps_;  ///< R3: per table, per cap
  std::span<std::uint8_t> scratch_;             ///< set_preference's check (participant 0)
  std::span<Status> faults_;                    ///< per cluster: its driver's, read after the job
  Inputs* inputs_ = nullptr;  ///< the job's inputs (one, in its own granule); null before init
  // -- The protocol's words (none on the Cortex-M7), each alone in its granules -----------------------------
  std::span<TicketWord> claims_;          ///< every table's units, then the sub-block units
  std::span<TicketWord> release_;         ///< per cluster
  std::span<TicketWord> captured_;        ///< per cluster: make_ticket(g, samples captured, 0)
  std::span<CountWord> counts_;           ///< cluster c, participant p: [c * max_participants_ + p]
  std::span<CountWord> subblock_counts_;  ///< per participant
  std::span<Progress> progress_;          ///< one
  /// One: debug builds count the workers inside fn (a shared counter), for settle()'s check. Carved in
  /// every build but the Cortex-M7's; only debug builds read-modify-write it (participate()).
  std::span<CountWord> inside_;
  std::span<HeldBlock> held_;  ///< participant p: [p * held_blocks_, (p + 1) * held_blocks_)
  // -- Sizes, state and the binding -------------------------------------------------------------------------
  std::size_t held_blocks_ = 0;     ///< held blocks per participant (sizes())
  int max_participants_ = 0;        ///< the spec's bound: the words are sized for it
  bool ready_ = false;              ///< init succeeded
  bool running_ = false;            ///< inside executor_->run: R12's check (the caller's alone, R11)
  Status last_fault_ = Status::ok;  ///< last_fault()
  // The binding.
  Executor* executor_ = nullptr;  ///< the executor jobs run on; null: unbound
  JobFn fn_ = nullptr;            ///< &entry<Wait> for the bound policy
  bool serial_ = false;           ///< the bound policy is SerialSync (no words: run() takes no baseline)
};

// ===========================================================================================================
// One participant's part in a job
// ===========================================================================================================

/// One participant's view of one job: built by participate() on that participant's stack for the
/// call, and gone when its role ends. It holds the policy (one per participant and job, from
/// JobCall::wait_ctx), the call's index, cap and generation, the caller's floating-point control,
/// and what this participant holds (a driver, a trailing unit, sample-scope units). Every member
/// function runs on this participant's thread only; the plan and its words are shared.
template <WaitPolicy Wait>
class JobPlan::Participant {
 public:
  /// The participant `call` names, in `plan`'s job of generation call.generation.
  Participant(JobPlan& plan, const JobCall& call) noexcept
      : plan_(plan),
        wait_(call.wait_ctx),
        p_(call.participant),
        cap_(call.participants),
        g_(call.generation),
        fp_copy_(call.fp_control) {}
  /// Not copyable: one per participant and call.
  Participant(const Participant&) = delete;
  Participant& operator=(const Participant&) = delete;

  // -- The three roles --------------------------------------------------------------------------------------

  /// SerialSync: participant 0 alone, every claim granted and every wait met in serial order. The
  /// main driver, then the sub-block units, drivers before the others, each in plan order (R8c), so
  /// each driver runs before the units that read its captures. No protocol word is touched.
  /// (The tests' serial twin. The faults are still recorded: admit() runs as in drive().)
  void serial() noexcept BDSM_NONBLOCKING {
    // 1. The main cluster's samples, whole.
    if (!plan_.clusters_.empty()) drive_serial(0);
    // 2. The sub-block units in two passes over plan order, the drivers first, then the trailing
    //    and plain units: every capture a trailing unit reads exists before it runs (R8c).
    for (int pass = 0; pass < 2; ++pass) {
      for (const SubBlock& sb : plan_.subblocks_) {
        if ((sb.kind == SubBlockKind::driver) != (pass == 0)) continue;
        const int n = plan_.inputs_->samples;
        if (sb.kind == SubBlockKind::driver) {
          drive_serial(sb.cluster);
        } else if (sb.kind == SubBlockKind::trailing) {
          for (int s = 0; s < n; ++s) sb.trail(sb.ctx, s, p_);
        } else {
          sb.fn(sb.ctx, n, p_);
        }
      }
    }
    // 3. The outputs, in plan order.
    mix();
  }

  /// Participant 0: the main driver, then the end-of-job rule (R8c): every sub-block unit still
  /// unclaimed, drivers before the others, each in plan order; then the wait for those others hold.
  /// When it returns every unit of the job is complete, so run() may return (5.2 item 6).
  /// Participant 0 never leaves a job: it ignores a policy's leave advice, and comes back for every
  /// unit the policy made it pass over. Test: "participant 0 comes back for every sub-block unit it
  /// passed over, while workers drive and leave".
  void caller() noexcept BDSM_NONBLOCKING {
    // 1. The main cluster's samples, on the audio thread (5.4); until that loop ends participant 0
    //    claims only cluster 0's phase units (R8, R8a).
    if (!plan_.clusters_.empty()) drive(0);
    // 2. The end-of-job rule: every sub-block unit still unclaimed, in rounds until none is passed
    //    over; in each round the drivers first, then the others (R8c).
    const Ticket t = subblock_ticket(g_);
    const auto count = static_cast<std::uint32_t>(plan_.subblocks_.size());
    // A unit passed over brings participant 0 back for another round. The flag is this loop's own:
    // the drivers and trailing units it runs in the round use skipped_ for their phases.
    bool passed_over = false;
    do {
      passed_over = false;
      for (int pass = 0; pass < 2; ++pass) {
        for (std::uint32_t j = 0; j < count; ++j) {
          const SubBlock& sb = plan_.subblocks_[j];
          if ((sb.kind == SubBlockKind::driver) != (pass == 0)) continue;
          TicketWord& w = plan_.claims_[plan_.units_.size() + j];
          // Taken in this job already (a relaxed look; try_claim's acquire load and its exchange
          // decide).
          if (w.ticket.load(std::memory_order_relaxed) >= t) continue;
          // R8b: a trailing unit only once its driver is claimed (a driver the policy made it skip
          // above may still be unclaimed).
          if (sb.kind == SubBlockKind::trailing && !driver_claimed(sb.cluster)) {
            passed_over = true;
            continue;
          }
          if (wait_.before_claim(site(Switch::claim_subblock, cluster_of(sb), static_cast<std::int32_t>(j),
                                      -1, t)) == ClaimAdvice::skip) {
            passed_over = true;  // participant 0 never leaves a job: it comes back for the unit
            continue;
          }
          if (!try_claim(w, t)) continue;
          // A claim may close the job for a parked worker, and a driver's makes its trailing units
          // claimable (R8b): either may end someone's wait.
          wait_.signal(plan_.progress());
          run_subblock(j, t);
        }
      }
    } while (passed_over);
    // 3. Every sub-block unit counted, the workers' included: this job's sum from run()'s baseline,
    //    compared modulo 2^32. (The mutant M9 waits for none: the serial twin's bits and
    //    ThreadSanitizer catch it.)
    const std::uint32_t target = plan_.inputs_->subblock_base + count;
    wait_.wait_for(
        site(Switch::wait_subblock, -1, -1, -1, t), [&] { return subblock_sum() == target; },
        plan_.progress());
    // 4. The outputs, in plan order.
    mix();  // after the counts' acquire loads: every unit's output is visible here (R7)
  }

  /// A worker: claims phase units of any cluster's open phase of its generation, and sub-block units
  /// while it holds nothing, until the job is closed for it: every cluster's release word at end (or
  /// a newer generation) and every sub-block unit claimed. A straggler finds it closed at once and
  /// claims nothing (R4, R5).
  /// Each round: note the words' state; work every open phase it may (R4, R8a); claim one sub-block
  /// unit if it holds nothing (R8, R8a, R8b); go round again after any work, else leave if the job is
  /// closed, else wait for any word to change. Tests: the elastic controls and the straggler
  /// (test_pool.cpp's "the elastic controls and the straggler under the hooked spin policy: the
  /// twin's bits, no deadlock, a straggler that claims nothing"; test_mutants.cpp's mutant M6 case).
  void worker() noexcept BDSM_NONBLOCKING {
    for (;;) {
      // 1. The words' sum before anything is decided from them, the holds' end included: a change
      //    after it ends the wait below, and refresh_holds sees every capture the sum saw (the same
      //    words, read again). Taken after refresh_holds, a capture that ends a hold could land
      //    between the two: the hold kept, the sum already final, and the wait would never end.
      //    (No switch point falls between the two statements, so no test can force that order: the
      //    argument and the hang it fixed are the evidence, PROGRESS.md, P3.2.)
      const Ticket seen = state_sum();
      refresh_holds();
      bool ran = false;
      skipped_ = false;
      // 2. Every cluster with an open phase of this job (R4); holding sample-scope units, only their
      //    cluster (R8a).
      for (std::uint32_t c = 0; c < plan_.clusters_.size() && !left_; ++c) {
        if (held_count_ > 0 && c != hold_cluster_) continue;  // R8a: holding, its own cluster only
        const Ticket r = plan_.release_[c].ticket.load(std::memory_order_acquire);
        if (r < first_ticket(g_) || r >= end_ticket(g_)) continue;  // R4: an open phase of g only
        if (work_phase(c, r, -1)) ran = true;
      }
      // 3. R8, R8a: sub-block units (drivers, trailing units) only while holding nothing, so no
      //    participant holds two units that wait, nor a unit that waits on its own driver.
      if (!left_ && held_count_ == 0 && claim_subblock()) ran = true;
      // 4. Leave on the policy's advice (given only where it held nothing); round again at once
      //    after any work or a unit passed over; leave once the job is closed for it (R5); else wait
      //    until any release, captured or sub-block claim word changes, or the job closes.
      if (left_) break;
      if (ran || skipped_) continue;
      if (closed()) break;
      wait_.wait_for(
          site(Switch::wait_work, -1, -1, -1, 0), [&] { return state_sum() != seen || closed(); },
          plan_.progress());
    }
    // 5. R9: the worker's own floating-point control back, if the caller's was written.
    leave_fp();
  }

 private:
  /// Participant 0, once every sub-block unit is complete: their outputs mixed in plan order.
  /// In plan order whoever ran the units, so the mixed output is the serial order's bit for bit
  /// (5.2's amendment). A unit without a mix is skipped.
  void mix() noexcept {
    const int n = plan_.inputs_->samples;
    for (const SubBlock& sb : plan_.subblocks_) {
      if (sb.mix != nullptr) sb.mix(sb.ctx, n, p_);
    }
  }

  // -- Serial (SerialSync) ----------------------------------------------------------------------------------

  /// Cluster c's samples on participant 0 alone: per sample, each stage's step, then every unit of
  /// the phase it names in the cap-1 map's order (a permutation of the table: fill() writes one, and
  /// set_preference accepts nothing else). No claim, count or wait. Faults are recorded as drive()
  /// records them; a phase that admit() refuses runs whole here, as drive() runs it alone.
  void drive_serial(std::uint32_t c) noexcept {
    const Cluster& cl = plan_.clusters_[c];
    const int n = plan_.inputs_->samples;
    for (int s = 0; s < n; ++s) {
      std::uint64_t opened = 0;
      std::uint32_t phases = 0;
      for (int stage = 0;; ++stage) {
        const int k = cl.step(cl.ctx, s, stage, p_);
        if (k == kSampleEnd) break;
        // A kind beyond the cluster's: a fault, and the sample ends (as in drive()).
        if (k < 0 || std::cmp_greater_equal(k, cl.phases)) {
          plan_.faults_[c] = Status::invalid_argument;
          break;
        }
        const Phase& ph = plan_.phases_[cl.first_phase + static_cast<std::uint32_t>(k)];
        const Table& tb = plan_.tables_[ph.table];
        (void)admit(c, cl, ph, tb, ++phases, opened);  // a fault is recorded; the phase runs whole either way
        const MapView m = plan_.map(tb, 1);
        for (std::uint32_t i = 0; i < tb.units; ++i) {  // the cap-1 map's order: a permutation
          const std::uint32_t u = m.order[i].load(std::memory_order_relaxed);
          wait_.unit_boundary(
              site(Switch::unit_begin, static_cast<std::int32_t>(c), static_cast<std::int32_t>(u), s, 0));
          ph.fn(ph.ctx, u, p_);
          wait_.unit_boundary(
              site(Switch::unit_end, static_cast<std::int32_t>(c), static_cast<std::int32_t>(u), s, 0));
        }
      }
    }
  }

  // -- The driver -------------------------------------------------------------------------------------------

  /// A driver's per-phase checks of its step's choice, the same under every policy: true if the
  /// phase may be published. Otherwise the cluster's fault is recorded and the driver runs the phase
  /// alone (a phase beyond max_phases_per_sample, whose instance the plan did not budget; a
  /// sample-scope table opened twice in a sample, which would give a unit two holders, or continued
  /// unopened, which would have none).
  /// `phases` counts the sample's phases so far, this one included; `opened` is the sample's mask of
  /// sample-scope tables opened. An opening refused for the budget leaves its bit clear, so that the
  /// table's continuing phases are refused too and run alone: their units have no holder. Test: "a
  /// driver step beyond its phase bound runs alone, the same at P = 1 and in serial, and is reported".
  bool admit(std::uint32_t c, const Cluster& cl, const Phase& ph, const Table& tb, std::uint32_t phases,
             std::uint64_t& opened) noexcept {
    bool ok = phases <= cl.max_phases;
    if (tb.scope == ClaimScope::sample) {
      const std::uint64_t bit = std::uint64_t{1} << tb.sample_bit;
      if (ph.role == PhaseRole::claims) {
        if ((opened & bit) != 0) ok = false;
        if (ok) opened |= bit;
      } else if ((opened & bit) == 0) {
        ok = false;
      }
    }
    if (!ok) plan_.faults_[c] = Status::invalid_argument;
    return ok;
  }

  /// Cluster c's sample loop for the job (a driver: 5.2's amendment; participant 0 for the main
  /// cluster, any participant that claimed it for the others).
  /// The overview's "A driver's sample", step by step. The participant holds the driver until the
  /// loop ends (driving_). It writes the cluster's release and captured words and its fault, and
  /// waits only for its own phases' counts, which the units it claimed itself help complete (R6).
  /// Tests: the synthetic job's identity cases; test_mutants.cpp's "mutants M5, M7, M8, M9: ..."
  /// (M7, one row of counts shared by every cluster, hangs a driver's wait: the watchdog reports it).
  void drive(std::uint32_t c) noexcept {
    const Cluster& cl = plan_.clusters_[c];
    const int n = plan_.inputs_->samples;  // R1: read after the claim (participant 0: its own)
    TicketWord& release = plan_.release_[c];
    TicketWord& captured = plan_.captured_[c];
    const auto ci = static_cast<std::int32_t>(c);
    driving_ = true;  // R8, R8a: until its loop ends, only this cluster's phase units (work_phase(c))
    // 1. The target: a baseline summed over participants 0..P-1 now, before this cluster's first
    //    phase opens (every count of it is still: no unit of it can be claimed in g before then),
    //    plus the units of the phases opened since. Participants above a smaller cap keep their
    //    counts unsummed.
    const std::uint32_t base = sum(c);
    std::uint32_t expected = 0;
    std::uint32_t instance = 0;
    // 2. No sample captured yet in this job: (g, 0, 0). A trailing unit waits for (g, s + 1, 0), and
    //    a hold of sample s ends there (hold()). Stored before the first release, so whoever sees
    //    this job's first phase sees it too.
    captured.ticket.store(make_ticket(g_, 0, 0), std::memory_order_release);
    for (int s = 0; s < n; ++s) {
      std::uint64_t opened = 0;
      std::uint32_t phases = 0;
      for (int stage = 0;; ++stage) {
        // 3. The stage's serial work; it names the next phase kind, or ends the sample.
        const int k = cl.step(cl.ctx, s, stage, p_);
        if (k == kSampleEnd) break;
        // A kind beyond the cluster's: a fault, and the sample ends.
        if (k < 0 || std::cmp_greater_equal(k, cl.phases)) {
          plan_.faults_[c] = Status::invalid_argument;
          break;
        }
        const auto kind = static_cast<std::uint32_t>(k);
        const Phase& ph = plan_.phases_[cl.first_phase + kind];
        const Table& tb = plan_.tables_[ph.table];
        // 4. Beyond the plan's bounds: the phase runs here, alone and unpublished, every unit in
        //    index order and none counted. The release word keeps the last phase's ticket, whose
        //    units are all taken, so no one else runs any of it; every participant count gives the
        //    same bits.
        if (!admit(c, cl, ph, tb, ++phases, opened)) {
          for (std::uint32_t u = 0; u < tb.units; ++u) {  // unpublished: nobody else can claim it
            wait_.unit_boundary(site(Switch::unit_begin, ci, static_cast<std::int32_t>(u), s, 0));
            ph.fn(ph.ctx, u, p_);
            wait_.unit_boundary(site(Switch::unit_end, ci, static_cast<std::int32_t>(u), s, 0));
          }
          continue;
        }
        // 5. Published: the next instance's ticket, stored with release after the step's writes,
        //    so a participant that acquires it sees them (R7); then a signal for parked workers.
        const Ticket r = make_ticket(g_, ++instance, kind);
        release.ticket.store(r, std::memory_order_release);  // R7: the step's writes, then the units
        wait_.signal(plan_.progress());
        expected += tb.units;
        // 6. R6: the driver takes every unit still unclaimed, so it waits only on units that run.
        do {  // R6: every unit of the phase claimed (or this driver's held parts run) before it waits
          skipped_ = false;
          (void)work_phase(c, r, s);
        } while (skipped_);
        // 7. Every unit of every phase opened so far, counted: sum()'s acquire loads give the driver
        //    every unit's writes (R7) before its next stage reads them. The difference is exact
        //    modulo 2^32 (the "counts across their 2^32 wrap" cases).
        wait_.wait_for(
            site(Switch::wait_count, ci, -1, s, r), [&] { return sum(c) - base == expected; },
            plan_.progress());
      }
      // 8. The sample's end: the driver's own holds end with it, and the capture is published with
      //    release (its writes reach the trailing units, R7), (g, s + 1, 0).
      if (held_count_ > 0 && hold_cluster_ == c) drop_holds();  // the sample's holds end with it
      captured.ticket.store(make_ticket(g_, static_cast<std::uint32_t>(s) + 1, 0), std::memory_order_release);
      wait_.signal(plan_.progress());
    }
    // 9. The cluster closed for this job, after its last capture (R5).
    release.ticket.store(end_ticket(g_), std::memory_order_release);  // R5: after the last capture
    wait_.signal(plan_.progress());
    driving_ = false;
  }

  // -- Phase units ------------------------------------------------------------------------------------------

  /// Cluster c's open phase r: claims its units, the participant's preferred ones first (5.4), then
  /// any, and runs each it wins; or, for a continuing phase, runs the parts of the units it holds.
  /// True if it ran any. Sets skipped_ if the policy passed over an unclaimed unit, and left_ if it
  /// advised leaving where the participant holds nothing.
  /// `sample` is the driver's sample, or -1 where the participant does not know it (a worker, a
  /// trailing unit): it only labels the switch points.
  bool work_phase(std::uint32_t c, Ticket r, int sample) noexcept {
    const Cluster& cl = plan_.clusters_[c];
    const std::uint32_t kind = ticket_kind(r);
    if (kind >= cl.phases) return false;  // never: a release word holds the cluster's kinds or end
    const Phase& ph = plan_.phases_[cl.first_phase + kind];
    const Table& tb = plan_.tables_[ph.table];
    // A continuing phase claims nothing: its units' holders run their parts.
    if (ph.role == PhaseRole::continues) return run_held(c, r, ph, tb, sample);
    bool ran = false;
    for_each_candidate(tb, [&](std::uint32_t u) {
      TicketWord& w = plan_.claims_[tb.first_unit + u];
      if (w.ticket.load(std::memory_order_relaxed) >= r) return false;  // taken in this phase
      // The policy's advice: skip it for now (skipped_ brings the caller back for it), leave
      // (honoured only holding nothing; a holder claims anyway), or claim.
      const ClaimAdvice a = wait_.before_claim(
          site(Switch::claim_unit, static_cast<std::int32_t>(c), static_cast<std::int32_t>(u), sample, r));
      if (a == ClaimAdvice::skip) {
        skipped_ = true;
        return false;
      }
      if (a == ClaimAdvice::leave && !holding()) {
        left_ = true;
        return true;
      }
      if (!try_claim(w, r)) return false;
      // Claimed: the unit is this participant's for this phase. R9 before its first unit runs; a
      // sample-scope unit is held for its table's continuing phases in this sample.
      enter_fp();
      if (tb.scope == ClaimScope::sample) hold(c, tb.first_unit + u);
      run_unit(c, ph, u, sample, r);
      ran = true;
      return false;
    });
    return ran;
  }

  /// The parts of the units this participant holds in cluster c, for continuing phase r, once.
  /// Once per phase instance: a worker sees the same open phase round after round, and
  /// hold_instance_ remembers the last instance it ran. Only the held units of this phase's table
  /// run (a participant may hold units of several sample-scope tables in one sample). Test: the
  /// synthetic job's scope check, scope_violations() == 0 in the identity cases: no continuing part
  /// runs off its unit's holder.
  bool run_held(std::uint32_t c, Ticket r, const Phase& ph, const Table& tb, int sample) noexcept {
    if (held_count_ == 0 || hold_cluster_ != c) return false;
    if (plan_.captured_[c].ticket.load(std::memory_order_acquire) >= hold_until_) {
      drop_holds();  // the hold's sample has ended (this phase is a later sample's)
      return false;
    }
    const std::uint32_t instance = ticket_instance(r);
    if (instance <= hold_instance_) return false;  // this phase's parts are done
    hold_instance_ = instance;
    bool ran = false;
    for (std::uint32_t i = 0; i < held_count_; ++i) {
      const std::uint32_t u = held(i);
      if (u >= tb.first_unit && u < tb.first_unit + tb.units) {
        run_unit(c, ph, u - tb.first_unit, sample, r);
        ran = true;
      }
    }
    return ran;
  }

  /// Runs unit u (its index in its table) of phase ph and counts it on this participant's count of
  /// cluster c: the count's release store carries the unit's writes to the driver (R7), and the
  /// signal wakes a driver that parked. Between the policy's unit_boundary switch points.
  void run_unit(std::uint32_t c, const Phase& ph, std::uint32_t u, int sample, Ticket r) noexcept {
    const auto ci = static_cast<std::int32_t>(c);
    wait_.unit_boundary(site(Switch::unit_begin, ci, static_cast<std::int32_t>(u), sample, r));
    ph.fn(ph.ctx, u, p_);
    advance(
        plan_.counts_[c * static_cast<std::size_t>(plan_.max_participants_) + static_cast<std::size_t>(p_)]);
    wait_.signal(plan_.progress());
    wait_.unit_boundary(site(Switch::unit_end, ci, static_cast<std::int32_t>(u), sample, r));
  }

  /// The participant's preferred units in table tb for its cap (R3: relaxed, a torn read changes only
  /// the order of attempts), then every unit, from an offset that spreads the helpers. f(u) returns
  /// true to stop.
  /// The preferred share is order[starts[p], starts[p + 1]) of the map for this job's cap; an
  /// inconsistent read (b > e, or past the table) is skipped, and so is a torn entry past the
  /// table. The full pass then starts at n p / cap, this participant's own contiguous share, and
  /// wraps, so that helpers do not all contend on unit 0. A unit taken meanwhile is skipped by f.
  template <class F>
  void for_each_candidate(const Table& tb, F&& f) noexcept {
    const std::uint32_t n = tb.units;
    if (n == 0) return;
    const MapView m = plan_.map(tb, cap_);
    std::uint32_t b = m.starts[static_cast<std::size_t>(p_)].load(std::memory_order_relaxed);
    std::uint32_t e = m.starts[static_cast<std::size_t>(p_) + 1].load(std::memory_order_relaxed);
    if (b > e || e > n) b = e = 0;
    for (std::uint32_t i = b; i < e; ++i) {
      const std::uint32_t u = m.order[i].load(std::memory_order_relaxed);
      if (u < n && f(u)) return;
    }
    const auto start = static_cast<std::uint32_t>(std::uint64_t{n} * static_cast<std::uint32_t>(p_) /
                                                  static_cast<std::uint32_t>(cap_));
    for (std::uint32_t i = 0; i < n; ++i) {
      const std::uint32_t u = start + i < n ? start + i : start + i - n;
      if (f(u)) return;
    }
  }

  // -- Sample-scope holds -----------------------------------------------------------------------------------

  /// Records a sample-scope unit (its index among all units) claimed in cluster c's opening phase:
  /// held until the driver captures the current sample. The captured word is make_ticket(g, s, 0)
  /// while sample s's phases are open (it cannot pass s before this unit is counted).
  /// So the hold ends at (g, s + 1, 0), the capture of sample s. A unit of another sample or cluster
  /// starts a new hold (the old one has ended). The held list never fills: it is sized for the most
  /// sample-scope units of one cluster (sizes()), and a participant holds units of one cluster in one
  /// sample at most once each.
  void hold(std::uint32_t c, std::uint32_t unit) noexcept {
    const Ticket until = plan_.captured_[c].ticket.load(std::memory_order_acquire) + make_ticket(0, 1, 0);
    if (held_count_ == 0 || hold_cluster_ != c || hold_until_ != until) {
      held_count_ = 0;
      hold_cluster_ = c;
      hold_until_ = until;
      hold_instance_ = 0;
    }
    if (held_count_ < plan_.held_blocks_ * kHeldPerBlock) held(held_count_++) = unit;
  }
  /// Holds nothing from here: the hold's sample has been captured (or the driver ended it).
  void drop_holds() noexcept {
    held_count_ = 0;
    hold_cluster_ = ~std::uint32_t{0};
    hold_until_ = 0;
  }
  /// Drops the holds once the driver has captured their sample (an acquire load of the captured
  /// word): a holder that saw no continuing phase since learns here that its hold has ended.
  void refresh_holds() noexcept {
    if (held_count_ > 0 &&
        plan_.captured_[hold_cluster_].ticket.load(std::memory_order_acquire) >= hold_until_) {
      drop_holds();
    }
  }
  /// Entry i of this participant's held units, in its own granules of held_.
  [[nodiscard]] std::uint32_t& held(std::uint32_t i) noexcept {
    return plan_.held_[static_cast<std::size_t>(p_) * plan_.held_blocks_ + i / kHeldPerBlock]
        .unit[i % kHeldPerBlock];
  }

  // -- Sub-block units --------------------------------------------------------------------------------------

  /// A worker holding nothing: the first sub-block unit in plan order it can claim (a trailing unit
  /// once its driver is claimed, R8b), run whole and counted. True if it ran one.
  /// Plan order puts each driver before its trailing units (R8c), so a free worker reaches a driver
  /// first. The mutant M8 (claims per sample of the main cluster instead of per job) hangs: the
  /// watchdog reports it.
  bool claim_subblock() noexcept {
    const Ticket t = subblock_ticket(g_);
    for (std::uint32_t j = 0; j < plan_.subblocks_.size(); ++j) {
      TicketWord& w = plan_.claims_[plan_.units_.size() + j];
      if (w.ticket.load(std::memory_order_relaxed) >= t) continue;
      const SubBlock& sb = plan_.subblocks_[j];
      if (sb.kind == SubBlockKind::trailing && !driver_claimed(sb.cluster)) continue;  // R8b
      const ClaimAdvice a = wait_.before_claim(
          site(Switch::claim_subblock, cluster_of(sb), static_cast<std::int32_t>(j), -1, t));
      if (a == ClaimAdvice::skip) {
        skipped_ = true;
        continue;
      }
      if (a == ClaimAdvice::leave) {  // it holds nothing here
        left_ = true;
        return false;
      }
      if (!try_claim(w, t)) continue;
      // A claim can close the job for a parked worker, and a driver's makes its trailing units
      // claimable (R8b): either may end someone's wait.
      wait_.signal(plan_.progress());
      enter_fp();
      run_subblock(j, t);
      return true;
    }
    return false;
  }

  /// Cluster c's driver is claimed in this job (R8b's condition for its trailing units): its claim
  /// word, acquired, at subblock_ticket(g) or later. The main cluster's always is.
  [[nodiscard]] bool driver_claimed(std::uint32_t c) const noexcept {
    const std::int32_t d = plan_.clusters_[c].driver;
    if (d < 0) return true;  // the main cluster's: participant 0's from the job's start
    return plan_.claims_[plan_.units_.size() + static_cast<std::size_t>(d)].ticket.load(
               std::memory_order_acquire) >= subblock_ticket(g_);
  }

  /// Runs claimed sub-block unit j whole and counts it.
  /// A driver runs its cluster's samples (drive), a trailing unit its cluster's captures (trail), a
  /// plain one its fn over the job's samples. The count's release store carries the unit's writes
  /// to participant 0's wait (R7), and the signal wakes it if it parked.
  void run_subblock(std::uint32_t j, Ticket t) noexcept {
    const SubBlock& sb = plan_.subblocks_[j];
    const auto jj = static_cast<std::int32_t>(j);
    wait_.unit_boundary(site(Switch::unit_begin, cluster_of(sb), jj, -1, t));
    switch (sb.kind) {
      case SubBlockKind::driver:
        drive(sb.cluster);
        break;
      case SubBlockKind::trailing:
        trail(j);
        break;
      case SubBlockKind::plain:
        sb.fn(sb.ctx, plan_.inputs_->samples, p_);  // R1: n read after the claim
        break;
    }
    advance(plan_.subblock_counts_[static_cast<std::size_t>(p_)]);
    wait_.signal(plan_.progress());
    wait_.unit_boundary(site(Switch::unit_end, cluster_of(sb), jj, -1, t));
  }

  /// A trailing unit: its cluster's captures in sample order, each once the driver has published it
  /// (captured, R7). While it waits it helps its own cluster's open phase (R8a), so its driver, which
  /// claims its own units anyway (R6), cannot wait on it.
  /// (The driver never waits for the trailing unit itself: it waits only for its phases' units, and
  /// any this participant claims or holds it runs as soon as each phase opens, since its wait ends
  /// on any change of the release word.) It does not leave on end: it waits for its own capture,
  /// which the driver publishes before end (R5).
  void trail(std::uint32_t j) noexcept {
    const SubBlock& sb = plan_.subblocks_[j];
    const std::uint32_t c = sb.cluster;
    const int n = plan_.inputs_->samples;
    trailing_ = true;
    for (int s = 0; s < n; ++s) {
      const Ticket target = make_ticket(g_, static_cast<std::uint32_t>(s) + 1, 0);
      for (;;) {
        // 1. Sample s captured: its capture is visible (the acquire pairs with the driver's release).
        if (plan_.captured_[c].ticket.load(std::memory_order_acquire) >= target) break;
        // 2. Meanwhile, help the cluster's open phase of this job (R4, R8a); after any work, or a
        //    unit passed over, look again at once.
        refresh_holds();
        const Ticket r = plan_.release_[c].ticket.load(std::memory_order_acquire);
        if (r >= first_ticket(g_) && r < end_ticket(g_)) {
          skipped_ = false;
          if (work_phase(c, r, -1) || skipped_) continue;
        }
        // 3. Wait for the capture, or for the next phase (a change of the release word), whichever
        //    comes first.
        wait_.wait_for(
            site(Switch::wait_capture, static_cast<std::int32_t>(c), static_cast<std::int32_t>(j), s, target),
            [&] {
              return plan_.captured_[c].ticket.load(std::memory_order_acquire) >= target ||
                     plan_.release_[c].ticket.load(std::memory_order_relaxed) != r;
            },
            plan_.progress());
      }
      // 4. The sample's capture, read in sample order.
      sb.trail(sb.ctx, s, p_);
    }
    // Holds taken while helping end with the last capture, which is published by now.
    refresh_holds();
    trailing_ = false;
  }

  // -- The job's state, as a participant sees it ------------------------------------------------------------

  /// Cluster c's completion counts summed over this job's participants 0 .. cap - 1, modulo 2^32.
  /// The acquire loads pair with each owner's release (advance): every unit counted here has its
  /// writes visible to the reader (R7).
  [[nodiscard]] std::uint32_t sum(std::uint32_t c) const noexcept {
    std::uint32_t t = 0;
    const std::size_t row = c * static_cast<std::size_t>(plan_.max_participants_);
    for (int q = 0; q < cap_; ++q) {
      t += plan_.counts_[row + static_cast<std::size_t>(q)].count.load(std::memory_order_acquire);
    }
    return t;
  }
  /// The sub-block counts summed over this job's participants, modulo 2^32, acquired as sum()'s.
  [[nodiscard]] std::uint32_t subblock_sum() const noexcept {
    std::uint32_t t = 0;
    for (int q = 0; q < cap_; ++q) {
      t += plan_.subblock_counts_[static_cast<std::size_t>(q)].count.load(std::memory_order_acquire);
    }
    return t;
  }
  /// Every release, captured and sub-block claim word only grows, so their sum changes whenever any
  /// of them does: a wait for work ends on it.
  /// (The 64-bit sum wraps, but the words' growth during one wait is far below 2^64, so changes
  /// cannot cancel. Relaxed loads: the sum only says when to look again; the looks acquire.)
  [[nodiscard]] Ticket state_sum() const noexcept {
    Ticket t = 0;
    for (std::size_t c = 0; c < plan_.clusters_.size(); ++c) {
      t += plan_.release_[c].ticket.load(std::memory_order_relaxed);
      t += plan_.captured_[c].ticket.load(std::memory_order_relaxed);
    }
    for (std::size_t j = 0; j < plan_.subblocks_.size(); ++j) {
      t += plan_.claims_[plan_.units_.size() + j].ticket.load(std::memory_order_relaxed);
    }
    return t;
  }
  /// The job is over for this participant (R5): it holds nothing, every cluster's release word is at
  /// end or a later generation, and every sub-block unit is claimed.
  [[nodiscard]] bool closed() const noexcept {
    if (holding()) return false;
    for (std::size_t c = 0; c < plan_.clusters_.size(); ++c) {
      if (plan_.release_[c].ticket.load(std::memory_order_acquire) < end_ticket(g_)) return false;
    }
    const Ticket t = subblock_ticket(g_);
    for (std::size_t j = 0; j < plan_.subblocks_.size(); ++j) {
      if (plan_.claims_[plan_.units_.size() + j].ticket.load(std::memory_order_acquire) < t) return false;
    }
    return true;
  }

  /// The participant holds a unit that waits (a driver, a trailing unit) or sample-scope units: it
  /// may not leave the job (closed() is false), nor claim a sub-block unit (R8a), and no test's stop
  /// fires here (SwitchPoint::holding).
  [[nodiscard]] bool holding() const noexcept { return driving_ || trailing_ || held_count_ > 0; }
  /// A sub-block unit's cluster for its switch points: -1 for a plain one.
  [[nodiscard]] static std::int32_t cluster_of(const SubBlock& sb) noexcept {
    return sb.kind == SubBlockKind::plain ? -1 : static_cast<std::int32_t>(sb.cluster);
  }
  /// A switch point as this participant describes it (sync.hpp, SwitchPoint).
  [[nodiscard]] SwitchPoint site(Switch what, std::int32_t cluster, std::int32_t unit, int sample,
                                 Ticket t) const noexcept {
    return SwitchPoint{what, holding(), p_, cluster, unit, sample, t, g_};
  }

  // -- Floating-point control (R9) --------------------------------------------------------------------------

  /// R9: a worker loads the caller's floating-point control at its first claim and restores its own
  /// at exit; participant 0 does neither (it is the caller). The copy has no status flags (x86).
  /// Once per job, before the first unit it claimed runs: its own register read, the caller's
  /// written only if the control bits differ (a register write saved when they match). Tests:
  /// "R9: workers run the caller's floating-point control and restore their own"; "fp_control: the
  /// caller under DenormalGuard, units in the subnormal range, the twin's bits; without the copy
  /// they differ".
  void enter_fp() noexcept {
    if (p_ == 0 || fp_entered_) return;
    fp_entered_ = true;
    fp_own_ = read_fp_control();
    if ((fp_own_ & ~kFpStatusFlags) != fp_copy_) {
      write_fp_control(fp_copy_);
      fp_written_ = true;
    }
  }
  /// At the worker's exit from the job: its own register back, status flags included, if enter_fp
  /// wrote the caller's.
  void leave_fp() noexcept {
    if (fp_written_) write_fp_control(fp_own_);
  }

  // -- The data members -------------------------------------------------------------------------------------

  JobPlan& plan_;                 ///< the plan, shared by every participant
  Wait wait_;                     ///< this participant's policy, from JobCall::wait_ctx
  const int p_;                   ///< its index in this job: 0 is the caller
  const int cap_;                 ///< the job's participant count: the sums run over 0 .. cap_ - 1
  const std::uint64_t g_;         ///< the job's generation, in every ticket it makes
  const std::uint64_t fp_copy_;   ///< the caller's control state (JobCall::fp_control), no flags
  std::uint64_t fp_own_ = 0;      ///< its own register, as enter_fp read it
  bool fp_entered_ = false;       ///< enter_fp has run in this job
  bool fp_written_ = false;       ///< enter_fp wrote the caller's control: leave_fp restores
  bool driving_ = false;          ///< inside drive(): holds a driver
  bool trailing_ = false;         ///< inside trail(): holds a trailing unit
  bool skipped_ = false;          ///< the policy passed over an unclaimed unit: come back for it
  bool left_ = false;             ///< the policy advised leaving, holding nothing: the worker leaves
  std::uint32_t held_count_ = 0;  ///< sample-scope units held (held(i))
  std::uint32_t hold_cluster_ = ~std::uint32_t{0};  ///< their cluster; ~0 for none
  std::uint32_t hold_instance_ = 0;                 ///< the last continuing instance whose parts ran
  Ticket hold_until_ = 0;  ///< the captured value that ends the hold: (g, s + 1, 0) for sample s
};

// ===========================================================================================================
// The job function's body
// ===========================================================================================================

// JobPlan::participate (declared in the class): checks the call, then gives the participant its
// role. Every participant runs it, under the policy the plan was bound with.
template <WaitPolicy Wait>
void JobPlan::participate(const JobCall& call) noexcept BDSM_NONBLOCKING {
  // Each fn checks its call (the descriptor is validated: kind, cap, index, generation).
  // (R1: the validated descriptor is one of the four things read before a first claim.)
  const bool valid = ready_ && call.kind == JobKind::step && call.participants >= 1 &&
                     call.participants <= max_participants_ && call.participant >= 0 &&
                     call.participant < call.participants && call.generation >= 1 &&
                     call.generation <= kMaxGeneration;
  // 1. Participant 0: an invalid call runs nothing and tells run() so (entry_fault); else the
  //    serial path under SerialSync, the caller's role otherwise.
  if (call.participant == 0) {
    if (!valid) {
      inputs_->entry_fault = Status::invalid_argument;
      return;
    }
    Participant<Wait> me(*this, call);
    if constexpr (Wait::kSerial) {
      me.serial();
    } else {
      me.caller();
    }
    return;
  }
  // 2. A worker: an invalid call returns at once, touching nothing; debug builds count it inside fn
  //    while it works (the rebinding check, settle()), the release on leaving pairing with that
  //    check's acquire.
  if constexpr (!Wait::kSerial) {  // SerialSync runs participant 0 alone: any other returns at once
    if (!valid) return;
#if !defined(NDEBUG)
    inside_[0].count.fetch_add(1, std::memory_order_relaxed);
#endif
    {
      Participant<Wait> me(*this, call);
      me.worker();
    }
#if !defined(NDEBUG)
    inside_[0].count.fetch_sub(1, std::memory_order_release);
#endif
  }
}

}  // namespace bdsm::rt
