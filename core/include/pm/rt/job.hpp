#pragma once
// The job plan: the job protocol's job side (ADR-0003 5.2, its amendment of 2026-12-14 and its
// protocol note of 2026-12-19; 5.4; the P3 plan, P3.2; read-protocol.md 3.4-3.13).
//
// A job runs one facade sub-block (1 to kControlPeriod samples) of several solver clusters at once.
// The plan, fixed when it is built (init) and immutable until the next init, holds:
// - per-sample clusters, each with a driver: its sample loop, written as a step function that runs
//   the cluster's serial work and names the phase that follows (or the sample's end). Cluster 0 is
//   the main one: participant 0 drives it, so the solver stays on the audio thread (5.4). Any other
//   cluster's driver is a sub-block unit some participant claims;
// - per cluster, unit tables (each unit owns rows of its cluster, disjoint within its table) and
//   phase kinds (a table and the function that runs one of its units). A unit is claimed per phase
//   instance (phase scope), or once per sample by the phase that opens its table in that sample and
//   held through the table's continuing phases there (sample scope, 5.2 item 4's rows);
// - sub-block units in plan order, each claimed once per job (sub-block scope): plain ones
//   {fn(ctx, n), ctx}, the claimable drivers, and trailing units, which read their cluster's
//   captures sample by sample.
// The protocol's words, carved from the arena at init: a claim word per unit; per cluster a release
// word (the driver's open phase as a ticket, kind end closing it), a captured word, and a completion
// count per participant; per job the sub-block units' counts per participant and the progress word.
//
// Exactness: the plan's functions do all the arithmetic, and none is templated on the wait policy,
// so every instantiation (SpinWait, SerialSync, the pools' and the tests' policies) runs the same
// machine code for it (2.4 item 7). Units of one phase own disjoint rows and are independent, so
// which participant runs which, and in what order, changes no bit; every reduction runs serially in
// a driver's step, in its source order.
//
// The rules (the P3 plan's R1-R12), each kept where the code below names it:
// R1 before its first claim a participant reads only the validated descriptor, immutable plan data,
//    the protocol's words and the preference maps; R2 every phase's unit set is fixed by the plan;
// R3 the preference maps are relaxed atomics; R4 a claim only in a phase whose release word carries
//    the participant's generation; R5 every wait leaves on a newer generation or on end, so end is
//    released only after the job's last capture; R6 a driver claims its open phase's unclaimed units
//    before it waits; R7 data moves only along release and acquire pairs on the protocol's words;
// R8 a unit that waits on a driver is never claimed by that driver's participant before its loop
//    ends; R8a a participant holding a unit that waits (a driver, a trailing unit, or sample-scope
//    units) claims only its own cluster's phase units until it ends, never a sub-block unit; R8b a
//    trailing unit is claimable only by a participant holding nothing, once its driver is claimed or
//    done (the main cluster's from the start); R8c participant 0, after its driver, takes the
//    sub-block units left, drivers first, and the plan puts each driver before its trailing units
//    (checked at init); R9 fp_control is loaded at a worker's first claim and its own restored at
//    exit; R10 a job never crosses a control tick (checked at entry); R11 one caller per executor;
//    R12 fn never calls run.
//
// Refusals (Status; a refused call changes nothing): init refuses a spec that breaks the plan's
// rules (invalid_argument: a null function, the claim order, rows repeated in a table, a bound
// exceeded) or does not fit the arena (out_of_memory); set_preference refuses a map that is not a
// permutation of the table's units (a row map missing or repeating a row); run refuses a job that
// crosses a tick or a cap outside 1 .. the bound and the executor's maximum (invalid_argument),
// runs nothing unbound or unbuilt (not_ready), refuses a call from inside one of its own jobs (R12,
// not_ready) before it writes anything, and passes on the executor's refusals; a driver step
// that breaks the plan's bounds is no refusal (the job runs, the same at every participant count)
// and is reported by last_fault(). bind and init
// quiesce the bound executor first; debug builds then refuse (not_ready) if a worker is still inside
// fn: a rebinding that its executor's quiesce did not wait for.
//
// The Cortex-M7 (PM_EMBEDDED) binds SerialSync only: no 64-bit word is carved or touched there.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "pm/config.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/sync.hpp"

namespace pm::rt {

#if defined(PM_EMBEDDED)
inline constexpr bool kEmbeddedBuild = true;
#else
inline constexpr bool kEmbeddedBuild = false;
#endif

// ---- The plan's functions (never templated on a wait policy) -----------------------------------

/// Runs unit `unit` of a phase (its part, for a continuing phase of a sample-scope table) on
/// `participant`, which may use per-participant scratch. Writes only the unit's own rows.
using UnitFn = void (*)(void* ctx, std::uint32_t unit, int participant) noexcept PM_NONBLOCKING;
/// A driver's step: runs the serial work of `stage` (0, 1, ... within the sample) of `sample` and
/// returns the phase kind to open next (an index into its cluster's phases), or kSampleEnd. After
/// the phase's count is complete the driver calls it again with stage + 1. A pass count that depends
/// on the data is a step that returns the pass's kind again until its serial reduction says stop.
using DriverStepFn = int (*)(void* ctx, int sample, int stage, int participant) noexcept PM_NONBLOCKING;
/// A plain sub-block unit: steps its cluster, which synchronizes with no other, `samples` samples.
using SubBlockFn = void (*)(void* ctx, int samples, int participant) noexcept PM_NONBLOCKING;
/// A trailing unit's sample: reads its cluster's capture of `sample`, in sample order.
using TrailFn = void (*)(void* ctx, int sample, int participant) noexcept PM_NONBLOCKING;

inline constexpr int kSampleEnd = -1;

enum class ClaimScope : std::uint8_t {
  phase,   ///< claimed in every phase instance that uses the table
  sample,  ///< claimed by the table's opening phase, held through its continuing phases in the sample
};
enum class PhaseRole : std::uint8_t {
  claims,     ///< claims the table's units (a sample-scope table has exactly one such phase)
  continues,  ///< a sample-scope table's later phase: each holder runs its units' parts
};
enum class SubBlockKind : std::uint8_t { plain, driver, trailing };

// ---- The spec an owner builds a plan from ------------------------------------------------------

/// The rows of its cluster a unit owns in its phase, [row_begin, row_end): it reads and writes them
/// and no other unit of its table names them.
struct UnitSpec {
  std::uint32_t row_begin = 0;
  std::uint32_t row_end = 0;
};
struct TableSpec {
  ClaimScope scope = ClaimScope::phase;
  std::span<const UnitSpec> units;
};
struct PhaseSpec {
  std::uint32_t table = 0;  ///< an index into its cluster's tables
  UnitFn fn = nullptr;
  void* ctx = nullptr;
  PhaseRole role = PhaseRole::claims;
};
struct ClusterSpec {
  DriverStepFn step = nullptr;
  void* ctx = nullptr;
  std::uint32_t rows = 0;  ///< the cluster's rows; every unit's rows lie within them
  /// The most phases its step opens in one sample (the data-dependent passes at their most); bounds
  /// the phase instances a job opens (the ticket's 14 bits). A sample that opens more runs the
  /// excess on the driver alone and the job reports invalid_argument.
  std::uint32_t max_phases_per_sample = 1;
  std::span<const TableSpec> tables;
  std::span<const PhaseSpec> phases;  ///< a phase's ticket kind is its index here
};
struct SubBlockSpec {
  SubBlockKind kind = SubBlockKind::plain;
  std::uint32_t cluster = 0;  ///< driver: 1 .. clusters - 1; trailing: the cluster it reads; plain: unused
  SubBlockFn fn = nullptr;    ///< plain
  TrailFn trail = nullptr;    ///< trailing
  void* ctx = nullptr;
  /// Optional, plain and trailing units: participant 0 mixes the unit's output for the job's samples
  /// (into the job's output, say), every unit's in plan order once all of them are complete, before
  /// run() returns (5.2's amendment: Level 0, whoever ran the units).
  SubBlockFn mix = nullptr;
};
struct JobSpec {
  int max_participants = 1;                 ///< the participant bound the words are sized for
  std::span<const ClusterSpec> clusters;    ///< [0]: the main cluster, which participant 0 drives
  std::span<const SubBlockSpec> subblocks;  ///< in plan order (R8c)
};

// ---- The job plan -------------------------------------------------------------------------------

/// Tests' access to a plan's protocol words (defined by tests only, as ClusterTestAccess is:
/// tests/cpp/job_fixture.hpp): its completion counts seeded and read (their 2^32 wrap), and its
/// words printed in a watchdog's report. JobPlan befriends it.
struct JobPlanTestAccess;

class JobPlan {
 public:
  /// The sanity bound on JobSpec::max_participants (read-protocol 3.12; no compile-time cap below it).
  static constexpr int kMaxParticipants = 64;
  /// The bound on ClusterSpec::max_phases_per_sample: a job of kControlPeriod samples then opens
  /// fewer than kMaxInstance phase instances per cluster, so no ticket's instance overflows.
  static constexpr std::uint32_t kMaxPhasesPerSample = (kMaxInstance - 1) / kControlPeriod;
  /// Sample-scope tables per cluster (the driver keeps one bit per table per sample).
  static constexpr std::uint32_t kMaxSampleTables = 64;
  /// Units per table, tables, phases, clusters and sub-block units, each at most this.
  static constexpr std::size_t kMaxEntries = std::size_t{1} << 20U;

  JobPlan() noexcept = default;
  JobPlan(const JobPlan&) = delete;
  JobPlan& operator=(const JobPlan&) = delete;
  JobPlan(JobPlan&&) = delete;
  JobPlan& operator=(JobPlan&&) = delete;
  /// Quiesces the bound executor: no straggler reads this plan after it (5.2's protocol note, 1(c)).
  /// The executor must outlive the plan (5.2: the executor outlives the engine).
  ~JobPlan() {
    if (executor_ != nullptr) executor_->quiesce();
  }

  /// The bytes init(spec) carves from its arena, the arena's padding included.
  [[nodiscard]] static std::size_t required_bytes(const JobSpec& spec) noexcept {
    const Sizes z = sizes(spec);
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

  /// Builds the plan from `spec`, checking it (the class comment's refusals; R8c's order among
  /// them: a trailing unit before its cluster's driver is refused), and carves the protocol's words,
  /// zeroed. A plan bound to an executor stays bound: init quiesces it first (debug builds refuse,
  /// not_ready, if a worker is still inside fn). The preference maps start as identity orders split
  /// into contiguous shares. On failure the plan is not ready (run refuses) until an init succeeds;
  /// a refused spec (invalid_argument) leaves the plan as it was.
  Status init(Arena& arena, const JobSpec& spec) noexcept {
    if (!settle()) return Status::not_ready;
    const Status v = validate(spec);
    if (v != Status::ok) return v;
    ready_ = false;
    const Sizes z = sizes(spec);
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
    if (arena.failed()) return Status::out_of_memory;
    max_participants_ = spec.max_participants;
    held_blocks_ = z.held_blocks;
    fill(spec);
    ready_ = true;
    return Status::ok;
  }

  /// Off the audio thread: binds the executor jobs run on, with wait policy Wait (the pool's own:
  /// pools export using Wait = ..., and the real-time pool static-asserts Wait::kRealtime). Quiesces
  /// the executor bound before (debug builds refuse, not_ready, if a worker is still inside fn
  /// after it) and zeroes the claim, release and captured words, since a new executor's generations
  /// start again. SerialSync needs an executor of one participant (invalid_argument otherwise).
  template <WaitPolicy Wait>
  Status bind(Executor& executor) noexcept {
    static_assert(!kEmbeddedBuild || Wait::kSerial, "the Cortex-M7 runs SerialSync only (ADR-0003 5.7)");
    if (!ready_) return Status::not_ready;
    if (Wait::kSerial && executor.max_participants() != 1) return Status::invalid_argument;
    if (!settle()) return Status::not_ready;
    if constexpr (!Wait::kSerial) zero_words();
    executor_ = &executor;
    fn_ = &JobPlan::entry<Wait>;
    serial_ = Wait::kSerial;
    return Status::ok;
  }

  /// Off the audio thread: the bound executor's quiesce() (teardown; before freeing what fn reads).
  void quiesce() noexcept {
    if (executor_ != nullptr) executor_->quiesce();
  }

  /// Table `table` of cluster `cluster`'s preference map for jobs of cap `cap` (LPT, 5.4): `order`
  /// a permutation of the table's units, participant p preferring order[starts[p] .. starts[p + 1]),
  /// with starts[0] = 0 <= ... <= starts[cap] = units. Called by participant 0 between jobs (at a
  /// tick, say); stragglers may read the map meanwhile, so it is relaxed atomics and a torn read only
  /// changes the order of a straggler's attempts (R3). Refused (invalid_argument, map unchanged):
  /// an index or cap out of range, a unit missing or repeated, starts out of order.
  Status set_preference(std::uint32_t cluster, std::uint32_t table, int cap,
                        std::span<const std::uint32_t> order,
                        std::span<const std::uint32_t> starts) noexcept PM_NONBLOCKING {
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
    for (std::uint32_t u = 0; u < n; ++u) scratch_[u] = 0;
    for (const std::uint32_t u : order) {
      if (u >= n || scratch_[u] != 0)
        return Status::invalid_argument;  // a unit repeated (so another missing)
      scratch_[u] = 1;
    }
    const MapView m = map(tb, cap);
    for (std::uint32_t i = 0; i < n; ++i) m.order[i].store(order[i], std::memory_order_relaxed);
    for (std::size_t p = 0; p <= ucap; ++p) m.starts[p].store(starts[p], std::memory_order_relaxed);
    return Status::ok;
  }

  /// Entry i of that map's order (tests and diagnostics); ~0 for an index out of range.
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
  Status run(int samples, int participants, std::uint64_t sample_time) noexcept PM_NONBLOCKING {
    if (!ready_ || executor_ == nullptr) return Status::not_ready;
    const int left_in_tick = kControlPeriod - static_cast<int>(sample_time % kControlPeriod);
    if (samples < 1 || samples > left_in_tick) return Status::invalid_argument;  // R10
    if (participants < 1 || participants > max_participants_ ||
        participants > executor_->max_participants()) {
      return Status::invalid_argument;
    }
    if (running_) return Status::not_ready;  // R12: fn called run; refused before any write
    inputs_->samples = samples;
    inputs_->entry_fault = Status::ok;
    for (Status& f : faults_) f = Status::ok;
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
    running_ = true;
    const Status s = executor_->run(Job{fn_, this, JobKind::step, fp_control_copy()}, participants);
    running_ = false;
    if (s != Status::ok) return s;
    if (inputs_->entry_fault != Status::ok) return inputs_->entry_fault;  // nothing ran
    last_fault_ = Status::ok;
    for (const Status f : faults_) {
      if (f != Status::ok) last_fault_ = f;
    }
    return Status::ok;
  }

  /// For the last job that ran: invalid_argument if a driver's step broke the plan's bounds (a phase
  /// beyond its cluster's kinds or its max_phases_per_sample, a sample-scope table opened twice in a
  /// sample or continued unopened), else ok. The job still ran whole: a phase beyond the kinds ends
  /// the sample, and the others run on the driver alone, unpublished, the same at every participant
  /// count.
  [[nodiscard]] Status last_fault() const noexcept { return last_fault_; }

  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] bool bound() const noexcept { return executor_ != nullptr; }
  [[nodiscard]] int max_participants() const noexcept { return max_participants_; }

 private:
  friend struct JobPlanTestAccess;
  template <WaitPolicy Wait>
  class Participant;

  // The plan, flattened (immutable between inits: read by any participant at any time, R1).
  struct Cluster {
    DriverStepFn step;
    void* ctx;
    std::uint32_t rows, max_phases;
    std::uint32_t first_table, tables, first_phase, phases;
    std::int32_t driver;  // its driver among the sub-block units; -1 for the main cluster
    std::uint32_t held;   // the most units one participant can hold here: its sample tables' units
  };
  struct Table {
    std::uint32_t cluster, first_unit, units, first_map;
    ClaimScope scope;
    std::uint32_t sample_bit;  // sample scope: the table's bit in its driver's per-sample mask
  };
  struct Unit {
    std::uint32_t cluster, row_begin, row_end;
  };
  struct Phase {
    std::uint32_t cluster, table;
    UnitFn fn;
    void* ctx;
    PhaseRole role;
  };
  struct SubBlock {
    SubBlockKind kind;
    std::uint32_t cluster;
    SubBlockFn fn;
    TrailFn trail;
    void* ctx;
    SubBlockFn mix;
  };
  // Written by participant 0 between jobs, read by participant 0 and, after a claim, by workers (R1).
  struct alignas(kSharingGranule) Inputs {
    int samples;
    std::uint32_t subblock_base;
    Status entry_fault;
  };
  // A participant's held units (sample scope), in granules of its own: written by it alone.
  static constexpr std::uint32_t kHeldPerBlock = kSharingGranule / sizeof(std::uint32_t);
  struct alignas(kSharingGranule) HeldBlock {
    std::array<std::uint32_t, kHeldPerBlock> unit;
  };
  struct MapView {
    std::span<std::atomic<std::uint32_t>> order, starts;
  };
  struct Sizes {
    std::size_t clusters = 0, tables = 0, units = 0, phases = 0, subblocks = 0, participants = 0;
    std::size_t map_words = 0, max_table_units = 0, held_blocks = 0;
  };

  [[nodiscard]] static Sizes sizes(const JobSpec& spec) noexcept {
    Sizes z;
    const int pm = spec.max_participants;
    z.participants = pm >= 1 && pm <= kMaxParticipants ? static_cast<std::size_t>(pm) : 1;
    z.clusters = spec.clusters.size();
    z.subblocks = spec.subblocks.size();
    std::size_t most_held = 0;
    for (const ClusterSpec& c : spec.clusters) {
      z.tables += c.tables.size();
      z.phases += c.phases.size();
      std::size_t held = 0;
      for (const TableSpec& t : c.tables) {
        z.units += t.units.size();
        z.map_words += z.participants * (t.units.size() + z.participants + 1);
        if (t.units.size() > z.max_table_units) z.max_table_units = t.units.size();
        if (t.scope == ClaimScope::sample) held += t.units.size();
      }
      if (held > most_held) most_held = held;
    }
    z.held_blocks = (most_held + kHeldPerBlock - 1) / kHeldPerBlock;
    return z;
  }

  // The spec's checks (init's refusals). Nothing is carved before they pass.
  [[nodiscard]] static Status validate(const JobSpec& spec) noexcept {
    if (spec.max_participants < 1 || spec.max_participants > kMaxParticipants)
      return Status::invalid_argument;
    if (spec.clusters.size() > kMaxEntries || spec.subblocks.size() > kMaxEntries)
      return Status::invalid_argument;
    for (const ClusterSpec& c : spec.clusters) {
      if (c.step == nullptr) return Status::invalid_argument;  // a null hook
      if (c.max_phases_per_sample < 1 || c.max_phases_per_sample > kMaxPhasesPerSample) {
        return Status::invalid_argument;  // the ticket's instance limit
      }
      if (c.phases.size() > kMaxPhaseKinds || c.tables.size() > kMaxEntries) return Status::invalid_argument;
      std::size_t sample_tables = 0;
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
      if (sample_tables > kMaxSampleTables) return Status::invalid_argument;
      for (const PhaseSpec& ph : c.phases) {
        if (ph.fn == nullptr || ph.table >= c.tables.size()) return Status::invalid_argument;
        if (ph.role != PhaseRole::claims && ph.role != PhaseRole::continues) return Status::invalid_argument;
        if (ph.role == PhaseRole::continues && c.tables[ph.table].scope != ClaimScope::sample) {
          return Status::invalid_argument;
        }
      }
    }
    // Sub-block units: each claimable cluster's one driver, and each trailing unit after its
    // cluster's driver in plan order (R8c; the main cluster's driver is participant 0's from the start).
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

  // Copies the validated spec into the carved plan and sets the default preference maps.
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
        map_word += pm * (n + pm + 1);
        ++table;
      }
      for (const PhaseSpec& ps : cs.phases) {
        phases_[phase++] = Phase{ci, cl.first_table + ps.table, ps.fn, ps.ctx, ps.role};
      }
    }
    for (std::size_t j = 0; j < spec.subblocks.size(); ++j) {
      const SubBlockSpec& s = spec.subblocks[j];
      subblocks_[j] =
          SubBlock{s.kind, s.cluster, s.fn, s.trail, s.ctx, s.kind == SubBlockKind::driver ? nullptr : s.mix};
      if (s.kind == SubBlockKind::driver) clusters_[s.cluster].driver = static_cast<std::int32_t>(j);
    }
  }

  // Table tb's map for cap `cap`: order[units], then starts[cap + 1] (of a stride sized for the bound).
  [[nodiscard]] MapView map(const Table& tb, int cap) const noexcept {
    const auto pm = static_cast<std::size_t>(max_participants_);
    const std::size_t stride = tb.units + pm + 1;
    const std::size_t base = tb.first_map + (static_cast<std::size_t>(cap) - 1) * stride;
    return MapView{maps_.subspan(base, tb.units),
                   maps_.subspan(base + tb.units, static_cast<std::size_t>(cap) + 1)};
  }

  // Quiesces the bound executor; debug builds then check that no worker is inside fn (bind, init).
  [[nodiscard]] bool settle() noexcept {
    if (executor_ != nullptr) executor_->quiesce();
#if !defined(NDEBUG) && !defined(PM_EMBEDDED)
    if (!inside_.empty() && inside_[0].count.load(std::memory_order_acquire) != 0) return false;
#endif
    return true;
  }

  // A new executor's generations start again: older tickets must not refuse its claims. (None on
  // the Cortex-M7, whose SerialSync touches no word.)
  void zero_words() noexcept {
#if !defined(PM_EMBEDDED)
    for (TicketWord& w : claims_) w.ticket.store(0, std::memory_order_relaxed);
    for (TicketWord& w : release_) w.ticket.store(0, std::memory_order_relaxed);
    for (TicketWord& w : captured_) w.ticket.store(0, std::memory_order_relaxed);
#endif
  }

  [[nodiscard]] Progress& progress() noexcept { return progress_[0]; }

  // The JobFn every executor runs: one instantiation per wait policy.
  template <WaitPolicy Wait>
  static void entry(const JobCall& call) noexcept PM_NONBLOCKING {
    if (call.ctx != nullptr) static_cast<JobPlan*>(call.ctx)->participate<Wait>(call);
  }

  template <WaitPolicy Wait>
  void participate(const JobCall& call) noexcept PM_NONBLOCKING;

  std::span<Cluster> clusters_;
  std::span<Table> tables_;
  std::span<Unit> units_;
  std::span<Phase> phases_;
  std::span<SubBlock> subblocks_;
  std::span<std::atomic<std::uint32_t>> maps_;  // R3: per table, per cap
  std::span<std::uint8_t> scratch_;             // set_preference's check (participant 0)
  std::span<Status> faults_;                    // per cluster: its driver's, read after the job
  Inputs* inputs_ = nullptr;
  // The protocol's words (none on the Cortex-M7).
  std::span<TicketWord> claims_;          // every table's units, then the sub-block units
  std::span<TicketWord> release_;         // per cluster
  std::span<TicketWord> captured_;        // per cluster: make_ticket(g, samples captured, 0)
  std::span<CountWord> counts_;           // cluster c, participant p: [c * max_participants_ + p]
  std::span<CountWord> subblock_counts_;  // per participant
  std::span<Progress> progress_;          // one
  std::span<CountWord> inside_;           // one: debug builds count the workers inside fn (a shared counter)
  std::span<HeldBlock> held_;             // participant p: [p * held_blocks_, (p + 1) * held_blocks_)
  std::size_t held_blocks_ = 0;
  int max_participants_ = 0;
  bool ready_ = false;
  bool running_ = false;  // inside executor_->run: R12's check (the caller's alone, R11)
  Status last_fault_ = Status::ok;
  // The binding.
  Executor* executor_ = nullptr;
  JobFn fn_ = nullptr;
  bool serial_ = false;
};

// ---- One participant's part in a job ------------------------------------------------------------

template <WaitPolicy Wait>
class JobPlan::Participant {
 public:
  Participant(JobPlan& plan, const JobCall& call) noexcept
      : plan_(plan),
        wait_(call.wait_ctx),
        p_(call.participant),
        cap_(call.participants),
        g_(call.generation),
        fp_copy_(call.fp_control) {}
  Participant(const Participant&) = delete;
  Participant& operator=(const Participant&) = delete;

  // SerialSync: participant 0 alone, every claim granted and every wait met in serial order. The
  // main driver, then the sub-block units, drivers before the others, each in plan order (R8c), so
  // each driver runs before the units that read its captures. No protocol word is touched.
  void serial() noexcept PM_NONBLOCKING {
    if (!plan_.clusters_.empty()) drive_serial(0);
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
    mix();
  }

  // Participant 0: the main driver, then the end-of-job rule (R8c): every sub-block unit still
  // unclaimed, drivers before the others, each in plan order; then the wait for those others hold.
  // When it returns every unit of the job is complete, so run() may return (5.2 item 6).
  void caller() noexcept PM_NONBLOCKING {
    if (!plan_.clusters_.empty()) drive(0);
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
          wait_.signal(plan_.progress());
          run_subblock(j, t);
        }
      }
    } while (passed_over);
    const std::uint32_t target = plan_.inputs_->subblock_base + count;
    wait_.wait_for(
        site(Switch::wait_subblock, -1, -1, -1, t), [&] { return subblock_sum() == target; },
        plan_.progress());
    mix();  // after the counts' acquire loads: every unit's output is visible here (R7)
  }

  // A worker: claims phase units of any cluster's open phase of its generation, and sub-block units
  // while it holds nothing, until the job is closed for it: every cluster's release word at end (or
  // a newer generation) and every sub-block unit claimed. A straggler finds it closed at once and
  // claims nothing (R4, R5).
  void worker() noexcept PM_NONBLOCKING {
    for (;;) {
      // The words' sum before anything is decided from them, the holds' end included: a change
      // after it ends the wait below, and refresh_holds sees every capture the sum saw (the same
      // words, read again). Taken after refresh_holds, a capture that ends a hold could land between
      // the two: the hold kept, the sum already final, and the wait would never end.
      const Ticket seen = state_sum();
      refresh_holds();
      bool ran = false;
      skipped_ = false;
      for (std::uint32_t c = 0; c < plan_.clusters_.size() && !left_; ++c) {
        if (held_count_ > 0 && c != hold_cluster_) continue;  // R8a: holding, its own cluster only
        const Ticket r = plan_.release_[c].ticket.load(std::memory_order_acquire);
        if (r < first_ticket(g_) || r >= end_ticket(g_)) continue;  // R4: an open phase of g only
        if (work_phase(c, r, -1)) ran = true;
      }
      // R8, R8a: sub-block units (drivers, trailing units) only while holding nothing, so no
      // participant holds two units that wait, nor a unit that waits on its own driver.
      if (!left_ && held_count_ == 0 && claim_subblock()) ran = true;
      if (left_) break;
      if (ran || skipped_) continue;
      if (closed()) break;
      wait_.wait_for(
          site(Switch::wait_work, -1, -1, -1, 0), [&] { return state_sum() != seen || closed(); },
          plan_.progress());
    }
    leave_fp();
  }

 private:
  // Participant 0, once every sub-block unit is complete: their outputs mixed in plan order.
  void mix() noexcept {
    const int n = plan_.inputs_->samples;
    for (const SubBlock& sb : plan_.subblocks_) {
      if (sb.mix != nullptr) sb.mix(sb.ctx, n, p_);
    }
  }

  // ---- Serial (SerialSync) ----

  void drive_serial(std::uint32_t c) noexcept {
    const Cluster& cl = plan_.clusters_[c];
    const int n = plan_.inputs_->samples;
    for (int s = 0; s < n; ++s) {
      std::uint64_t opened = 0;
      std::uint32_t phases = 0;
      for (int stage = 0;; ++stage) {
        const int k = cl.step(cl.ctx, s, stage, p_);
        if (k == kSampleEnd) break;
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

  // ---- The driver ----

  // A driver's per-phase checks of its step's choice, the same under every policy: true if the
  // phase may be published. Otherwise the cluster's fault is recorded and the driver runs the phase
  // alone (a phase beyond max_phases_per_sample, whose instance the plan did not budget; a
  // sample-scope table opened twice in a sample, which would give a unit two holders, or continued
  // unopened, which would have none).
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

  // Cluster c's sample loop for the job (a driver: 5.2's amendment; participant 0 for the main
  // cluster, any participant that claimed it for the others).
  void drive(std::uint32_t c) noexcept {
    const Cluster& cl = plan_.clusters_[c];
    const int n = plan_.inputs_->samples;  // R1: read after the claim (participant 0: its own)
    TicketWord& release = plan_.release_[c];
    TicketWord& captured = plan_.captured_[c];
    const auto ci = static_cast<std::int32_t>(c);
    driving_ = true;  // R8, R8a: until its loop ends, only this cluster's phase units (work_phase(c))
    // The target: a baseline summed over participants 0..P-1 now, before this cluster's first phase
    // opens (every count of it is still: no unit of it can be claimed in g before then), plus the
    // units of the phases opened since. Participants above a smaller cap keep their counts unsummed.
    const std::uint32_t base = sum(c);
    std::uint32_t expected = 0;
    std::uint32_t instance = 0;
    captured.ticket.store(make_ticket(g_, 0, 0), std::memory_order_release);
    for (int s = 0; s < n; ++s) {
      std::uint64_t opened = 0;
      std::uint32_t phases = 0;
      for (int stage = 0;; ++stage) {
        const int k = cl.step(cl.ctx, s, stage, p_);
        if (k == kSampleEnd) break;
        if (k < 0 || std::cmp_greater_equal(k, cl.phases)) {
          plan_.faults_[c] = Status::invalid_argument;
          break;
        }
        const auto kind = static_cast<std::uint32_t>(k);
        const Phase& ph = plan_.phases_[cl.first_phase + kind];
        const Table& tb = plan_.tables_[ph.table];
        if (!admit(c, cl, ph, tb, ++phases, opened)) {
          for (std::uint32_t u = 0; u < tb.units; ++u) {  // unpublished: nobody else can claim it
            wait_.unit_boundary(site(Switch::unit_begin, ci, static_cast<std::int32_t>(u), s, 0));
            ph.fn(ph.ctx, u, p_);
            wait_.unit_boundary(site(Switch::unit_end, ci, static_cast<std::int32_t>(u), s, 0));
          }
          continue;
        }
        const Ticket r = make_ticket(g_, ++instance, kind);
        release.ticket.store(r, std::memory_order_release);  // R7: the step's writes, then the units
        wait_.signal(plan_.progress());
        expected += tb.units;
        do {  // R6: every unit of the phase claimed (or this driver's held parts run) before it waits
          skipped_ = false;
          (void)work_phase(c, r, s);
        } while (skipped_);
        wait_.wait_for(
            site(Switch::wait_count, ci, -1, s, r), [&] { return sum(c) - base == expected; },
            plan_.progress());
      }
      if (held_count_ > 0 && hold_cluster_ == c) drop_holds();  // the sample's holds end with it
      captured.ticket.store(make_ticket(g_, static_cast<std::uint32_t>(s) + 1, 0), std::memory_order_release);
      wait_.signal(plan_.progress());
    }
    release.ticket.store(end_ticket(g_), std::memory_order_release);  // R5: after the last capture
    wait_.signal(plan_.progress());
    driving_ = false;
  }

  // ---- Phase units ----

  // Cluster c's open phase r: claims its units, the participant's preferred ones first (5.4), then
  // any, and runs each it wins; or, for a continuing phase, runs the parts of the units it holds.
  // True if it ran any. Sets skipped_ if the policy passed over an unclaimed unit, and left_ if it
  // advised leaving where the participant holds nothing.
  bool work_phase(std::uint32_t c, Ticket r, int sample) noexcept {
    const Cluster& cl = plan_.clusters_[c];
    const std::uint32_t kind = ticket_kind(r);
    if (kind >= cl.phases) return false;  // never: a release word holds the cluster's kinds or end
    const Phase& ph = plan_.phases_[cl.first_phase + kind];
    const Table& tb = plan_.tables_[ph.table];
    if (ph.role == PhaseRole::continues) return run_held(c, r, ph, tb, sample);
    bool ran = false;
    for_each_candidate(tb, [&](std::uint32_t u) {
      TicketWord& w = plan_.claims_[tb.first_unit + u];
      if (w.ticket.load(std::memory_order_relaxed) >= r) return false;  // taken in this phase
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
      enter_fp();
      if (tb.scope == ClaimScope::sample) hold(c, tb.first_unit + u);
      run_unit(c, ph, u, sample, r);
      ran = true;
      return false;
    });
    return ran;
  }

  // The parts of the units this participant holds in cluster c, for continuing phase r, once.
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

  void run_unit(std::uint32_t c, const Phase& ph, std::uint32_t u, int sample, Ticket r) noexcept {
    const auto ci = static_cast<std::int32_t>(c);
    wait_.unit_boundary(site(Switch::unit_begin, ci, static_cast<std::int32_t>(u), sample, r));
    ph.fn(ph.ctx, u, p_);
    advance(
        plan_.counts_[c * static_cast<std::size_t>(plan_.max_participants_) + static_cast<std::size_t>(p_)]);
    wait_.signal(plan_.progress());
    wait_.unit_boundary(site(Switch::unit_end, ci, static_cast<std::int32_t>(u), sample, r));
  }

  // The participant's preferred units in table tb for its cap (R3: relaxed, a torn read changes only
  // the order of attempts), then every unit, from an offset that spreads the helpers. f(u) returns
  // true to stop.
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

  // ---- Sample-scope holds ----

  // Records a sample-scope unit (its index among all units) claimed in cluster c's opening phase:
  // held until the driver captures the current sample. The captured word is make_ticket(g, s, 0)
  // while sample s's phases are open (it cannot pass s before this unit is counted).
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
  void drop_holds() noexcept {
    held_count_ = 0;
    hold_cluster_ = ~std::uint32_t{0};
    hold_until_ = 0;
  }
  void refresh_holds() noexcept {
    if (held_count_ > 0 &&
        plan_.captured_[hold_cluster_].ticket.load(std::memory_order_acquire) >= hold_until_) {
      drop_holds();
    }
  }
  [[nodiscard]] std::uint32_t& held(std::uint32_t i) noexcept {
    return plan_.held_[static_cast<std::size_t>(p_) * plan_.held_blocks_ + i / kHeldPerBlock]
        .unit[i % kHeldPerBlock];
  }

  // ---- Sub-block units ----

  // A worker holding nothing: the first sub-block unit in plan order it can claim (a trailing unit
  // once its driver is claimed, R8b), run whole and counted. True if it ran one.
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

  [[nodiscard]] bool driver_claimed(std::uint32_t c) const noexcept {
    const std::int32_t d = plan_.clusters_[c].driver;
    if (d < 0) return true;  // the main cluster's: participant 0's from the job's start
    return plan_.claims_[plan_.units_.size() + static_cast<std::size_t>(d)].ticket.load(
               std::memory_order_acquire) >= subblock_ticket(g_);
  }

  // Runs claimed sub-block unit j whole and counts it.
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

  // A trailing unit: its cluster's captures in sample order, each once the driver has published it
  // (captured, R7). While it waits it helps its own cluster's open phase (R8a), so its driver, which
  // claims its own units anyway (R6), cannot wait on it.
  void trail(std::uint32_t j) noexcept {
    const SubBlock& sb = plan_.subblocks_[j];
    const std::uint32_t c = sb.cluster;
    const int n = plan_.inputs_->samples;
    trailing_ = true;
    for (int s = 0; s < n; ++s) {
      const Ticket target = make_ticket(g_, static_cast<std::uint32_t>(s) + 1, 0);
      for (;;) {
        if (plan_.captured_[c].ticket.load(std::memory_order_acquire) >= target) break;
        refresh_holds();
        const Ticket r = plan_.release_[c].ticket.load(std::memory_order_acquire);
        if (r >= first_ticket(g_) && r < end_ticket(g_)) {
          skipped_ = false;
          if (work_phase(c, r, -1) || skipped_) continue;
        }
        wait_.wait_for(
            site(Switch::wait_capture, static_cast<std::int32_t>(c), static_cast<std::int32_t>(j), s, target),
            [&] {
              return plan_.captured_[c].ticket.load(std::memory_order_acquire) >= target ||
                     plan_.release_[c].ticket.load(std::memory_order_relaxed) != r;
            },
            plan_.progress());
      }
      sb.trail(sb.ctx, s, p_);
    }
    refresh_holds();
    trailing_ = false;
  }

  // ---- The job's state, as a participant sees it ----

  [[nodiscard]] std::uint32_t sum(std::uint32_t c) const noexcept {
    std::uint32_t t = 0;
    const std::size_t row = c * static_cast<std::size_t>(plan_.max_participants_);
    for (int q = 0; q < cap_; ++q) {
      t += plan_.counts_[row + static_cast<std::size_t>(q)].count.load(std::memory_order_acquire);
    }
    return t;
  }
  [[nodiscard]] std::uint32_t subblock_sum() const noexcept {
    std::uint32_t t = 0;
    for (int q = 0; q < cap_; ++q) {
      t += plan_.subblock_counts_[static_cast<std::size_t>(q)].count.load(std::memory_order_acquire);
    }
    return t;
  }
  // Every release, captured and sub-block claim word only grows, so their sum changes whenever any
  // of them does: a wait for work ends on it.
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
  // The job is over for this participant (R5): it holds nothing, every cluster's release word is at
  // end or a later generation, and every sub-block unit is claimed.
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

  [[nodiscard]] bool holding() const noexcept { return driving_ || trailing_ || held_count_ > 0; }
  [[nodiscard]] static std::int32_t cluster_of(const SubBlock& sb) noexcept {
    return sb.kind == SubBlockKind::plain ? -1 : static_cast<std::int32_t>(sb.cluster);
  }
  [[nodiscard]] SwitchPoint site(Switch what, std::int32_t cluster, std::int32_t unit, int sample,
                                 Ticket t) const noexcept {
    return SwitchPoint{what, holding(), p_, cluster, unit, sample, t, g_};
  }

  // R9: a worker loads the caller's floating-point control at its first claim and restores its own
  // at exit; participant 0 does neither (it is the caller). The copy has no status flags (x86).
  void enter_fp() noexcept {
    if (p_ == 0 || fp_entered_) return;
    fp_entered_ = true;
    fp_own_ = read_fp_control();
    if ((fp_own_ & ~kFpStatusFlags) != fp_copy_) {
      write_fp_control(fp_copy_);
      fp_written_ = true;
    }
  }
  void leave_fp() noexcept {
    if (fp_written_) write_fp_control(fp_own_);
  }

  JobPlan& plan_;
  Wait wait_;
  const int p_;
  const int cap_;
  const std::uint64_t g_;
  const std::uint64_t fp_copy_;
  std::uint64_t fp_own_ = 0;
  bool fp_entered_ = false;
  bool fp_written_ = false;
  bool driving_ = false;
  bool trailing_ = false;
  bool skipped_ = false;
  bool left_ = false;
  std::uint32_t held_count_ = 0;
  std::uint32_t hold_cluster_ = ~std::uint32_t{0};
  std::uint32_t hold_instance_ = 0;
  Ticket hold_until_ = 0;
};

template <WaitPolicy Wait>
void JobPlan::participate(const JobCall& call) noexcept PM_NONBLOCKING {
  // Each fn checks its call (the descriptor is validated: kind, cap, index, generation).
  const bool valid = ready_ && call.kind == JobKind::step && call.participants >= 1 &&
                     call.participants <= max_participants_ && call.participant >= 0 &&
                     call.participant < call.participants && call.generation >= 1 &&
                     call.generation <= kMaxGeneration;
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

}  // namespace pm::rt
