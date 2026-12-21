#pragma once
// -- Junctions / ClusterPlan: a cluster's units of work for its parallel step, and their memory -------------
// OBJECT:    one solver cluster's job plan (ADR-0003 4.2, 4.3; the P3 plan, P3.3): the cluster's work
//            per sample cut into units that participants claim: one unit per host row, holding that
//            row's strings as pieces in string order (a sub-range of a string run, a per-bank string,
//            a sub-stepped string), one per piece of the strings that hang on no row, and, in the
//            free phase only, one per host bank (its free pass); each phase kind's preferred owners
//            per participant cap (LPT on the plan's cost estimates); and the memory the cluster's job
//            needs, all carved at the cluster's init() from its capacity: the plan's records, the
//            block the job protocol's plan (rt::JobPlan) is built in at every prepare(), each
//            participant's scratch and the input log, which holds the next job's staged inputs.
// INVARIANT: every string is in exactly one piece and every piece in exactly one unit; a row unit's
//            pieces are its row's strings in string order, a run piece covers consecutive strings
//            of one run and nothing else, every other piece one string; units 0 .. rows - 1 are the
//            host rows in order, the strings on no row follow, and the free phase's table then holds
//            a unit per host bank in bank order; the preferred owners are a permutation of each
//            phase's units for every cap; the staged inputs' samples never decrease; the plan is
//            rebuilt by every successful prepare() and changes nothing a serial step() reads (no bit
//            of the serial step depends on it); count() and carve() take exactly the same bytes, in
//            one order.
// ENFORCED:  structural (build() visits the strings once, in order, and places each in the piece
//            its row's last piece ends at, or a new one); test: test_cluster_plan.cpp's "the plan's
//            rows hold their strings in string order, as run sub-ranges, per-bank and sub-stepped
//            pieces", "strings on no row get units of their own, after the rows", "the preferred
//            owners are LPT's, a permutation for every phase and cap", "Cluster::required_bytes is
//            exact with the job's memory, for every participant bound" and "a re-prepare rebuilds
//            the plan after a topology change"; property: test_cluster_plan.cpp's "binding fuzz:
//            refusals as documented, otherwise the serial twin's bits" (strings added, prepares and
//            inits in random sequences).
// SEE:       ADR-0003 4.2 (rows, LPT), 4.3 (S1: the row phases), 5.2 (the job protocol), 5.4 (elastic
//            participation: preferred owners, re-assigned at a tick); rt/job.hpp (rt::JobPlan, the
//            protocol this plan's spec feeds); cluster.hpp (Cluster::prepare(), which builds the plan,
//            and the Capacity fields that size it); cluster_job.hpp (the job that runs it).
//
// What a plan is. A cluster steps its parts one sample at a time (cluster.hpp's phase table). The
// parallel step (ADR-0003 4.3's schedule S1) keeps the solver serial on the audio thread and shares
// three per-string passes out to the participants of a job:
//
//   phase kind  JobPhase   per unit: in string order, each of its strings'
//   R1          free       free pass and hybrid terms, its free reaction chained onto R0H of the row;
//                          and a unit per host bank: the bank's free pass
//   R3          apply      dashpot effort, reaction chained onto the board's row effort, modal pass
//   R5          advance    boundary advance onto its host port's end flow
//
// (The units' work and the serial steps between the phases are the job path's, cluster_job.hpp.)
//
// A unit is the work one participant does on one row in one phase. Rows are the natural cut: every
// reduction of these passes (the row's R0H chain, the board's effort at the row) runs over one row's
// strings in string order (ADR-0003 2.2), so a unit that holds a whole row runs each chain whole, in
// its source order, wherever it runs: the bits do not depend on who runs which unit. Strings that
// hang on no row touch no chain; each of their pieces is a unit of its own.
//
// Why a host bank's free pass is an R1 unit. Every bank's free pass must run before the host
// elimination reads the free flows, and each touches its own bank alone (its state, its known
// efforts' row), so the passes may run in any order and anywhere. A host bank (a board: hundreds
// of modes and every host port) costs as much as several rows, so it gets a unit of its own in R1,
// beside the rows; the other banks (a hammer's one mode, a plate held by a junction) cost less than
// a claim and run serially on the driver before the elimination. Their bits are the same either way.
// (The P3 plan's next step, P3.4, splits the board's unit into mode and port ranges.) A host bank
// holds at least one string, on a row, so the free phase's table never holds more units than the
// capacity's room for a unit per host row and per string.
//
// Pieces. A row's strings, in string order, are cut where their path changes: string runs
// (string_layout.hpp: consecutive strings on consecutive segments of one layout, advanced by one
// segmented pass) can be advanced on any sub-range of segments with the same bits as the whole run
// (each segment's arithmetic touches that segment only), so the strings of one run that sit next to
// each other in string order on one row form one piece; a per-bank string and a sub-stepped string
// (substep.hpp: its modes live in its group's fast cluster) are a piece each. Each string keeps the
// path prepare() chose: the run and the per-bank path agree only up to the sign of a zero sum, so a
// string never switches.
//
// Preferred owners (ADR-0003 4.2 and 5.4: LPT, longest processing time first). Which participant
// runs which unit changes no bit, only time. For each phase kind and each participant cap 1 .. the
// bound, the plan sorts the units by their cost estimate, longest first, and gives each to the
// participant with the least work so far; each participant then tries its own units first (the
// job protocol's preference maps, rt::JobPlan::set_preference) and helps with the others after. The
// estimates are rough and relative (a string's modes plus a fixed overhead per string in R1 and R3,
// one per string in R5; a host bank's modes times its ports plus one, its free pass's multiply-adds,
// in R1): they only order the units. Cluster::set_job_preference replaces a map at
// any tick, when sleep or dampers change the costs.
//
// Its memory. A cluster carves every array at init() from its Capacity and keeps no arena after it
// (cluster.hpp), so everything its job will need is carved then, for the most the capacity allows:
// the units (a row each, a string each for the strings on no row), the pieces (a string each), the
// cost estimates and the LPT scratch, the spec's arrays, and the block rt::JobPlan carves its records
// and protocol words from at every prepare() (SubArena over it: the words zeroed, the maps
// reset), sized by rt::JobPlan::required_bytes of the largest plan the capacity can make. Then each
// participant's scratch, on 128-byte granules of its own, and the input log.
//
// Not here: the job itself (cluster_job.hpp: the driver, the units' work, binding); the protocol
// (rt/job.hpp); which phases the board's mode and port ranges, the sub-stepped groups and the
// output units add (the P3 plan, P3.4 and P3.5: the Capacity fields mode_ranges and port_ranges
// reserve their room in each phase's table now).

#include <cstddef>
#include <cstdint>
#include <new>
#include <span>

#include "pm/config.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/job.hpp"
#include "pm/rt/sync.hpp"

namespace pm {

// ===========================================================================================================
// The plan's vocabulary: phase kinds, pieces, units, inputs
// ===========================================================================================================

/// The phase kinds of a cluster's job (the overview's table, ADR-0003 4.3's S1): each its own table of
/// the same units, so that each has its own preferred owners per cap. The value is the phase's kind in
/// the job protocol's tickets and its table's index.
enum class JobPhase : std::uint8_t {
  free = 0,     ///< R1: the free passes and hybrid terms, each row's R0H chain; the host banks' free passes
  apply = 1,    ///< R3: the dashpot efforts, the reactions onto each row's board effort, the modal passes
  advance = 2,  ///< R5: the boundary advance
};
/// The phase kinds a cluster's job opens, at most, per sample (JobPhase's three).
inline constexpr int kJobPhases = 3;

/// How a piece's strings are advanced: the path prepare() chose for them (Cluster's StringSlot::run
/// and ::sub).
enum class PieceKind : std::uint8_t {
  run,      ///< a sub-range of a string run: the layout's segmented passes over its segments
  string,   ///< one per-bank string: its own bank's passes
  substep,  ///< one sub-stepped string: its host-rate record only (its group moves its modes)
};

/// Strings of one unit that are advanced together: `count` consecutive strings in string order from
/// `first`, all of one kind; several only for a run piece, whose strings are consecutive in one run.
struct PlanPiece {
  int first = 0;                       ///< its first string (the cluster's string index)
  int count = 1;                       ///< its strings: first .. first + count - 1
  int run = -1;                        ///< a run piece's run (the cluster's run index), else -1
  PieceKind kind = PieceKind::string;  ///< the path its strings take
};

/// One unit of every phase: a host row's strings, or a piece of the strings on no row. Its pieces are
/// ClusterPlan::pieces(u), in string order.
struct PlanUnit {
  int row = -1;         ///< the host row it owns (0 .. rows - 1), or -1: strings on no row
  int first_piece = 0;  ///< its first piece in the plan's piece array
  int pieces = 0;       ///< its pieces (0: a host row that carries no string, such as a junction's)
};

/// What the plan needs to know of one string (the cluster fills it from its slot).
struct PlanString {
  int row = -1;          ///< its host row, -1 on none (an unattached string)
  int run = -1;          ///< its run, -1 on the per-bank path or sub-stepped
  bool substep = false;  ///< a sub-stepped string (its group's fast cluster moves its modes)
  int modes = 0;         ///< its modes (the cost estimate's), 0 for a sub-stepped string here
};

/// Which row a staged known effort lands on: a part of this cluster, or of one of its groups' fast
/// clusters (a hammer's bank, a group string's interior port), which has no log of its own.
enum class JobInputTarget : std::uint8_t {
  bank,         ///< this cluster's bank row (Cluster::external_bank_effort)
  string,       ///< this cluster's string row (Cluster::external_string_effort)
  fast_bank,    ///< a bank row of group `group`'s fast cluster
  fast_string,  ///< a string row of group `group`'s fast cluster
};

/// One staged known effort of a job's input log (ADR-0003 4.8: a job's per-sample inputs): `effort`
/// [N at a point port] for the job's sample `sample` on the row `target` names, added as the per-step
/// calls add it (+=), in the order the log holds them, so a -0.0 or a NaN lands as it does today.
struct JobInput {
  double effort = 0.0;                           ///< the effort [N]
  std::int32_t index = 0;                        ///< the bank's or the string's index in its cluster
  std::int32_t group = -1;                       ///< fast targets: the group's index; else -1
  std::int16_t port = 0;                         ///< the bank's port, or the string's interior port
  JobInputTarget target = JobInputTarget::bank;  ///< the row's owner
  std::uint8_t sample = 0;                       ///< the job's sample it acts in, 0 .. kControlPeriod - 1
};

/// The per-sample hooks a cluster's job calls on its driver (cluster_job.hpp), when none are bound:
/// nothing. A hooks type has these three member templates; the driver calls them on participant 0,
/// with the job's sample index (0 .. samples - 1) and the job's Audit, statically (Hooks is a template
/// parameter of the driver): at_sample_begin before anything else of the sample, after_tail and then
/// at_sample_end after all of it, where the serial process() of an assembly runs its catch, its outputs
/// and its balance around step(). An assembly binds its own (Cluster::bind_executor).
struct NoJobHooks {
  /// Before the sample: nothing.
  template <bool Audit>
  void at_sample_begin(int /*sample*/) noexcept PM_NONBLOCKING {}
  /// After the sample's tail and tick: nothing.
  template <bool Audit>
  void after_tail(int /*sample*/) noexcept PM_NONBLOCKING {}
  /// At the sample's end: nothing.
  template <bool Audit>
  void at_sample_end(int /*sample*/) noexcept PM_NONBLOCKING {}
};

/// One 128-byte sharing granule of bytes (rt::kSharingGranule): the unit the job's block and the
/// participants' scratch are carved in, so that each starts on a granule of its own.
struct alignas(rt::kSharingGranule) PlanGranule {
  std::byte bytes[rt::kSharingGranule];  ///< raw storage, carved again by whoever uses it
};

// ===========================================================================================================
// ClusterPlan
// ===========================================================================================================

/// A cluster's job plan (the file comment) and the memory the cluster's job needs. Owned by its
/// cluster (Cluster::plan_); its arrays are views of the cluster's arena, carved at the cluster's
/// init() (carve) and filled at every successful prepare() (build, add_bank_units, lpt, spec), off the
/// audio thread, as the tests read them. A job reads the built records (the units, the pieces) on
/// every participant; the input log is the audio thread's: the cluster's staging calls append to it
/// between jobs, its driver reads it and the job's end clears it (participant 0 alone, in that order),
/// and each participant's scratch is its own.
class ClusterPlan {
 public:
  /// The counts its memory is carved for, from the cluster's capacity (Cluster::plan_sizes).
  struct Sizes {
    std::size_t participants = 0;  ///< the participant bound (Capacity::max_participants), >= 1
    std::size_t rows = 0;          ///< host rows at most (Capacity::host_ports)
    std::size_t strings = 0;       ///< strings at most (Capacity::strings): the most pieces
    std::size_t parts = 0;         ///< banks and strings at most: the one-part-one-use check's scratch
    /// Units per phase table at most: a unit per host row and per string, and the room reserved for
    /// the board's and split strings' ranges (Capacity::mode_ranges, port_ranges).
    std::size_t units = 0;
    std::size_t scratch = 0;  ///< doubles of scratch per participant (Capacity::participant_scratch)
    std::size_t log = 0;      ///< input log entries (Capacity::input_log, or its default)
  };

  /// The largest plan the counts allow, as the job protocol counts it: one cluster, a table and a
  /// phase per JobPhase, each table at z.units units, no sub-block unit.
  [[nodiscard]] static constexpr rt::JobPlan::Shape job_shape(const Sizes& z) noexcept {
    rt::JobPlan::Shape s;
    s.clusters = 1;
    s.tables = kJobPhases;
    s.units = kJobPhases * z.units;
    s.phases = kJobPhases;
    s.subblocks = 0;
    s.max_table_units = z.units;
    s.sample_units = 0;
    s.max_participants = static_cast<int>(z.participants);
    return s;
  }
  /// Granules of the block rt::JobPlan is built in: its required_bytes for the largest plan, rounded up.
  [[nodiscard]] static constexpr std::size_t job_granules(const Sizes& z) noexcept {
    return (rt::JobPlan::required_bytes(job_shape(z)) + sizeof(PlanGranule) - 1) / sizeof(PlanGranule);
  }
  /// Granules of one participant's scratch: its doubles, rounded up to whole granules.
  [[nodiscard]] static constexpr std::size_t scratch_granules(const Sizes& z) noexcept {
    return (z.scratch * sizeof(double) + sizeof(PlanGranule) - 1) / sizeof(PlanGranule);
  }

  /// Every allocation carve() makes for z, in its order, added to `sum` (Cluster's checked byte sum:
  /// sum.template add<U>(a, b, times) adds times blocks of a b objects of U as Arena::bytes_for counts
  /// them, granule padding included). Keep the two in step: Cluster::required_bytes is exact.
  template <class Sum>
  static constexpr void count(Sum& sum, const Sizes& z) noexcept {
    sum.template add<PlanUnit>(z.units);                  // units
    sum.template add<PlanPiece>(z.strings);               // pieces
    sum.template add<double>(z.units, kJobPhases);        // cost estimates, per phase kind
    sum.template add<std::uint32_t>(z.units, 1, 2);       // LPT: the sorted units, a map's order
    sum.template add<std::uint8_t>(z.units);              // LPT: each unit's owner
    sum.template add<double>(z.participants);             // LPT: each participant's load
    sum.template add<std::uint32_t>(z.participants + 1);  // LPT: a map's shares
    sum.template add<std::uint32_t>(z.participants);      // LPT: each share's cursor
    sum.template add<std::uintptr_t>(z.parts);            // the parts' addresses (one part, one use)
    sum.template add<rt::UnitSpec>(z.units);              // the spec: units, tables, phases, cluster
    sum.template add<rt::TableSpec>(kJobPhases);
    sum.template add<rt::PhaseSpec>(kJobPhases);
    sum.template add<rt::ClusterSpec>(1);
    sum.template add<PlanGranule>(job_granules(z));                      // rt::JobPlan's block
    sum.template add<PlanGranule>(z.participants, scratch_granules(z));  // the participants' scratch
    sum.template add<JobInput>(z.log);                                   // the input log
  }

  /// Carve everything count() counts, in its order (the cluster's init(), after its own arrays). On a
  /// failed allocation the arena's failed() is set and the cluster forgets the carving
  /// (Cluster::init). Each participant's scratch is value-initialized as doubles, one object at a
  /// time as Arena::alloc constructs its objects. Plan time.
  void carve(Arena& a, const Sizes& z) noexcept {
    units_ = a.alloc<PlanUnit>(z.units);
    pieces_ = a.alloc<PlanPiece>(z.strings);
    cost_ = a.alloc<double>(z.units * kJobPhases);
    sorted_ = a.alloc<std::uint32_t>(z.units);
    order_ = a.alloc<std::uint32_t>(z.units);
    owner_ = a.alloc<std::uint8_t>(z.units);
    load_ = a.alloc<double>(z.participants);
    starts_ = a.alloc<std::uint32_t>(z.participants + 1);
    cursor_ = a.alloc<std::uint32_t>(z.participants);
    parts_ = a.alloc<std::uintptr_t>(z.parts);
    unit_specs_ = a.alloc<rt::UnitSpec>(z.units);
    table_specs_ = a.alloc<rt::TableSpec>(kJobPhases);
    phase_specs_ = a.alloc<rt::PhaseSpec>(kJobPhases);
    cluster_spec_ = a.alloc<rt::ClusterSpec>(1);
    job_block_ = a.alloc<PlanGranule>(job_granules(z));
    const std::size_t sg = scratch_granules(z);
    scratch_block_ = a.alloc<PlanGranule>(z.participants * sg);
    log_ = a.alloc<JobInput>(z.log);
    max_units_ = z.units;
    participants_ = scratch_block_.size() == z.participants * sg ? z.participants : 0;
    scratch_doubles_ = z.scratch;
    scratch_stride_ = sg * sizeof(PlanGranule);
    // Each participant's scratch as doubles, constructed as Arena::alloc constructs its objects; the
    // block's bytes were zeroed by alloc's value-initialization.
    for (std::size_t p = 0; p < participants_; ++p)
      for (std::size_t i = 0; i < scratch_doubles_; ++i)
        ::new (static_cast<void*>(scratch_bytes(p) + i * sizeof(double))) double();
    rows_ = 0;
    n_units_ = 0;
    n_pieces_ = 0;
    bank_units_ = 0;
    lpt_units_ = 0;
    log_used_ = 0;
  }

  /// Every view dropped (the cluster's uninitialized state: Cluster::reset_uninitialized).
  void forget() noexcept { *this = ClusterPlan{}; }

  // =========================================================================================================
  // Plan time: build, the preferred owners, the spec
  // =========================================================================================================

  /// Build the units and pieces for `strings` strings on `rows` host rows (prepare(), after the runs
  /// and the host rows are built). describe(s) gives string s's PlanString. Rows take units 0 .. rows
  /// - 1; each row's pieces are its strings in string order, a string extending its row's last piece
  /// when it is the next string of the same run as the one before it in string order (that string is
  /// then the row's last); the strings on no row follow, a unit per piece, cut by the same rule. Each
  /// unit's cost estimates are summed from its strings (string_cost). False, leaving the plan empty,
  /// when the strings or rows exceed what carve() was sized for (the cluster checks its counts first,
  /// so a bound cluster never sees it). Plan time, O(strings + rows).
  template <class Describe>
  bool build(int strings, int rows, Describe&& describe) noexcept {
    rows_ = 0;
    n_units_ = 0;
    n_pieces_ = 0;
    bank_units_ = 0;  // add_bank_units() appends them again
    if (strings < 0 || rows < 0 || static_cast<std::size_t>(strings) > pieces_.size() ||
        static_cast<std::size_t>(rows) + static_cast<std::size_t>(strings) > units_.size())
      return false;
    // 1. Count each row's pieces (into its unit's pieces), and the pieces on no row.
    for (int h = 0; h < rows; ++h) units_[static_cast<std::size_t>(h)] = PlanUnit{h, 0, 0};
    int rowless = 0;
    PlanString prev{};
    for (int s = 0; s < strings; ++s) {
      const PlanString d = describe(s);
      const bool extends = s > 0 && extends_piece(prev, d);
      if (!extends) {
        if (d.row >= 0)
          ++units_[static_cast<std::size_t>(d.row)].pieces;
        else
          ++rowless;
      }
      prev = d;
    }
    // 2. Each row's first piece (the rows' pieces in row order, then the rowless pieces); the counts
    //    restart at zero and count again as the pieces are placed.
    int first = 0;
    for (int h = 0; h < rows; ++h) {
      PlanUnit& u = units_[static_cast<std::size_t>(h)];
      u.first_piece = first;
      first += u.pieces;
      u.pieces = 0;
    }
    rows_ = rows;
    n_units_ = rows + rowless;
    n_pieces_ = first + rowless;
    for (std::size_t k = 0; k < kJobPhases; ++k)
      for (std::size_t u = 0; u < static_cast<std::size_t>(n_units_); ++u) cost_[k * max_units_ + u] = 0.0;
    // 3. Place every string: in its row's last piece or a new one at the row's end; a string on no row
    //    in the last rowless piece or a new unit. The same rule as step 1, so the counts agree.
    int next_rowless = first;  // the next rowless piece's index
    prev = PlanString{};
    for (int s = 0; s < strings; ++s) {
      const PlanString d = describe(s);
      const bool extends = s > 0 && extends_piece(prev, d);
      int u = 0;
      if (d.row >= 0) {
        u = d.row;
        PlanUnit& unit = units_[static_cast<std::size_t>(u)];
        if (extends) {
          ++pieces_[static_cast<std::size_t>(unit.first_piece + unit.pieces - 1)].count;
        } else {
          pieces_[static_cast<std::size_t>(unit.first_piece + unit.pieces)] = piece_of(s, d);
          ++unit.pieces;
        }
      } else if (extends) {
        u = rows + (next_rowless - 1 - first);  // the unit of the last rowless piece placed
        ++pieces_[static_cast<std::size_t>(next_rowless - 1)].count;
      } else {
        u = rows + (next_rowless - first);
        units_[static_cast<std::size_t>(u)] = PlanUnit{-1, next_rowless, 1};
        pieces_[static_cast<std::size_t>(next_rowless)] = piece_of(s, d);
        ++next_rowless;
      }
      for (int k = 0; k < kJobPhases; ++k)
        cost_[static_cast<std::size_t>(k) * max_units_ + static_cast<std::size_t>(u)] +=
            string_cost(d, static_cast<JobPhase>(k));
      prev = d;
    }
    return true;
  }

  /// Append `banks` bank units to the free phase's table (after build(), at every prepare()): unit
  /// units() + i is the free pass of the cluster's i-th host bank (a bank a string hangs on, in bank
  /// order), with cost estimate cost(i) (relative, as string_cost's: the bank's multiply-adds per pass
  /// in modes' worth). The other phases' tables keep the row and rowless units alone. False, adding
  /// none, when the table would pass the units carve() was sized for: never for a cluster, whose host
  /// banks each hold at least one string on a row, a string with no unit of its own (Cluster::
  /// build_job_plan). Plan time, O(banks).
  template <class Cost>
  bool add_bank_units(int banks, Cost&& cost) noexcept {
    bank_units_ = 0;
    if (banks < 0 || static_cast<std::size_t>(n_units_) + static_cast<std::size_t>(banks) > max_units_)
      return false;
    // The free phase's row of the estimates: [free max_units_ + u], u = units() + i.
    const std::size_t row = static_cast<std::size_t>(JobPhase::free) * max_units_;
    for (int i = 0; i < banks; ++i)
      cost_[row + static_cast<std::size_t>(n_units_) + static_cast<std::size_t>(i)] = cost(i);
    bank_units_ = banks;
    return true;
  }

  /// LPT's preferred owners of phase k's units for cap participants (the file comment), into
  /// order[0 .. table_units(k)) and starts[0 .. cap]: participant p's units are order[starts[p],
  /// starts[p + 1]), in ascending unit order. The units sorted by cost, longest first (ties: the lower
  /// unit); each in turn to the participant with the least load so far (ties: the lower participant).
  /// The spans are this plan's scratch (order(), starts()), which rt::JobPlan::set_preference copies.
  /// cap within 1 .. the bound. Plan time, or at a tick (Cluster::set_job_preference's caller):
  /// O(units log units + units cap), no allocation.
  void lpt(JobPhase k, int cap) noexcept PM_NONBLOCKING {
    const auto n = static_cast<std::size_t>(table_units(k));
    lpt_units_ = static_cast<int>(n);
    const auto c = static_cast<std::size_t>(cap);
    // Phase k's row of the estimates, by pointer: a plan with no unit room has an empty cost_, whose
    // element 0 does not exist (the asan build's UBSan reported &cost_[0] on BM_JunctionCluster's
    // shape: no host row, no string).
    const double* cost = cost_.data() + static_cast<std::size_t>(k) * max_units_;
    // 1. The units, longest first: a heap sort on the index array, by (cost desc, index asc).
    for (std::size_t i = 0; i < n; ++i) sorted_[i] = static_cast<std::uint32_t>(i);
    const auto before = [cost](std::uint32_t a, std::uint32_t b) noexcept PM_NONBLOCKING {
      return cost[a] > cost[b] || (cost[a] == cost[b] && a < b);
    };
    heap_sort(sorted_.data(), n, before);
    // 2. Each to the least-loaded participant so far.
    for (std::size_t p = 0; p < c; ++p) load_[p] = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
      const std::uint32_t u = sorted_[i];
      std::size_t best = 0;
      for (std::size_t p = 1; p < c; ++p)
        if (load_[p] < load_[best]) best = p;
      owner_[u] = static_cast<std::uint8_t>(best);
      load_[best] += cost[u];
    }
    // 3. The shares: each participant's count, then its units in ascending order (a counting sort by
    //    owner, with a cursor per share: there may be more participants than units).
    for (std::size_t p = 0; p <= c; ++p) starts_[p] = 0;
    for (std::size_t u = 0; u < n; ++u) ++starts_[static_cast<std::size_t>(owner_[u]) + 1];
    for (std::size_t p = 0; p < c; ++p) starts_[p + 1] += starts_[p];
    for (std::size_t p = 0; p < c; ++p) cursor_[p] = starts_[p];
    for (std::size_t u = 0; u < n; ++u) order_[cursor_[owner_[u]]++] = static_cast<std::uint32_t>(u);
  }

  /// The job protocol's spec of the built plan: one cluster (its driver `step` with `ctx`), a table per
  /// JobPhase (phase scope: claimed per phase instance, ADR-0003 5.2's protocol note 1(f)), and a phase
  /// per JobPhase running fns[k] on its table. Every table holds the row and rowless units, 0 ..
  /// units() - 1; the free phase's also its bank units after them (add_bank_units). The cluster's
  /// rows, for the protocol's record and its disjointness check: one per unit of the free phase's
  /// table, unit u owning row u, so the other tables are prefixes of it. The arrays are this plan's
  /// scratch; rt::JobPlan::init copies them. Plan time.
  ///
  /// `fns` is a span, not a reference to an array: Apple clang 17 (LLVM 19, macOS 15's Xcode) drops
  /// the nonblocking attribute from the elements of an array of rt::UnitFn reached through a
  /// reference or a decayed pointer, and -Wfunction-effects then rejects fns[k]'s conversion back to
  /// rt::UnitFn (an error under -Werror). A span keeps the elements' type; LLVM 20 and later accept both.
  [[nodiscard]] rt::JobSpec spec(rt::DriverStepFn step, void* ctx,
                                 std::span<const rt::UnitFn, kJobPhases> fns, int participants) noexcept {
    const auto all = static_cast<std::size_t>(table_units(JobPhase::free));
    for (std::size_t u = 0; u < all; ++u)
      unit_specs_[u] = rt::UnitSpec{static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u) + 1};
    for (int k = 0; k < kJobPhases; ++k) {
      const auto ku = static_cast<std::size_t>(k);
      const std::span<const rt::UnitSpec> units(
          unit_specs_.data(), static_cast<std::size_t>(table_units(static_cast<JobPhase>(k))));
      table_specs_[ku] = rt::TableSpec{rt::ClaimScope::phase, units};
      phase_specs_[ku] = rt::PhaseSpec{static_cast<std::uint32_t>(k), fns[ku], ctx, rt::PhaseRole::claims};
    }
    cluster_spec_[0] =
        rt::ClusterSpec{step, ctx, static_cast<std::uint32_t>(all), kJobPhases, table_specs_, phase_specs_};
    return rt::JobSpec{participants, cluster_spec_, {}};
  }

  /// Whether any address among the first n of `parts()` (filled by the caller) repeats: one part used
  /// twice. Sorts them in place (a heap sort; deterministic), then compares neighbours. Plan time,
  /// O(n log n), no allocation.
  [[nodiscard]] bool repeats(std::size_t n) noexcept {
    if (n > parts_.size()) return false;
    heap_sort(parts_.data(), n,
              [](std::uintptr_t a, std::uintptr_t b) noexcept PM_NONBLOCKING { return a < b; });
    for (std::size_t i = 1; i < n; ++i)
      if (parts_[i] == parts_[i - 1]) return true;
    return false;
  }

  // =========================================================================================================
  // Reading the plan (any time; indices not checked)
  // =========================================================================================================

  /// Host rows of the built plan (the cluster's H at its last successful prepare()).
  [[nodiscard]] int rows() const noexcept { return rows_; }
  /// Units of the built plan: the rows, then the units on no row (every phase's table holds them).
  [[nodiscard]] int units() const noexcept { return n_units_; }
  /// The free phase's bank units, after units(): one per host bank (add_bank_units).
  [[nodiscard]] int bank_units() const noexcept { return bank_units_; }
  /// Phase k's table: units() units, and the bank units too in the free phase.
  [[nodiscard]] int table_units(JobPhase k) const noexcept {
    return n_units_ + (k == JobPhase::free ? bank_units_ : 0);
  }
  /// Pieces of the built plan, over every unit.
  [[nodiscard]] int pieces() const noexcept { return n_pieces_; }
  /// Unit u.
  [[nodiscard]] const PlanUnit& unit(int u) const noexcept { return units_[static_cast<std::size_t>(u)]; }
  /// Unit u's pieces, in string order.
  [[nodiscard]] std::span<const PlanPiece> pieces(int u) const noexcept {
    const PlanUnit& x = unit(u);
    return {pieces_.data() + x.first_piece, static_cast<std::size_t>(x.pieces)};
  }
  /// Unit u's cost estimate in phase k (relative: it only orders the units; 0 <= u < table_units(k)).
  [[nodiscard]] double cost(JobPhase k, int u) const noexcept {
    return cost_[static_cast<std::size_t>(k) * max_units_ + static_cast<std::size_t>(u)];
  }
  /// The last lpt()'s map: its order (its phase's table_units() entries) and its shares (cap + 1).
  [[nodiscard]] std::span<const std::uint32_t> order() const noexcept {
    return {order_.data(), static_cast<std::size_t>(lpt_units_)};
  }
  [[nodiscard]] std::span<const std::uint32_t> starts(int cap) const noexcept {
    return {starts_.data(), static_cast<std::size_t>(cap) + 1};
  }
  /// The one-part-one-use check's scratch: the caller writes the parts' addresses here, then repeats().
  [[nodiscard]] std::span<std::uintptr_t> parts() noexcept { return parts_; }
  /// The block rt::JobPlan carves its records and words from (a SubArena over it).
  [[nodiscard]] std::span<std::byte> job_block() noexcept { return std::as_writable_bytes(job_block_); }
  /// Participant p's scratch: Capacity::participant_scratch doubles on granules of its own, so that no
  /// two participants' units share a scratch line (no unit uses the cluster's shared scratch).
  [[nodiscard]] std::span<double> participant_scratch(int p) noexcept {
    if (p < 0 || static_cast<std::size_t>(p) >= participants_) return {};
    return {reinterpret_cast<double*>(scratch_bytes(static_cast<std::size_t>(p))), scratch_doubles_};
  }
  /// The input log's entries (its capacity).
  [[nodiscard]] std::span<JobInput> log() noexcept { return log_; }
  [[nodiscard]] std::size_t log_capacity() const noexcept { return log_.size(); }

  // -- The input log: the next job's staged inputs --------------------------------------------------------
  // The cluster stages a job's known efforts here between jobs (Cluster::stage_bank_effort and the
  // rest), in sample order, and its driver replays them sample by sample (cluster_job.hpp). Plan
  // data it is not: the log is written on the audio thread, by participant 0 only, between jobs.

  /// The staged inputs, in the order they were staged (their samples never decrease).
  [[nodiscard]] std::span<const JobInput> inputs() const noexcept { return {log_.data(), log_used_}; }
  /// Append one input; false (nothing staged) when the log is full. Real-time safe, O(1).
  bool push_input(const JobInput& in) noexcept PM_NONBLOCKING {
    if (log_used_ >= log_.size()) return false;
    log_[log_used_++] = in;
    return true;
  }
  /// Drop every staged input (a job has consumed them, or the caller withdraws them). O(1).
  void clear_inputs() noexcept PM_NONBLOCKING { log_used_ = 0; }

 private:
  /// String d extends the piece the string before it (prev, the next lower string index) ended: both
  /// on the same row (or both on none) and in the same run.
  static bool extends_piece(const PlanString& prev, const PlanString& d) noexcept {
    return d.run >= 0 && prev.run == d.run && prev.row == d.row;
  }
  /// A new piece holding string s alone, of its kind.
  static PlanPiece piece_of(int s, const PlanString& d) noexcept {
    const PieceKind k = d.run >= 0 ? PieceKind::run : d.substep ? PieceKind::substep : PieceKind::string;
    return PlanPiece{s, 1, d.run, k};
  }
  /// A string's relative cost in phase k: in R1 and R3 its modes plus kStringCost (its hybrid terms,
  /// its reaction and its chain), a sub-stepped string's kSubstepCost (its record's terms only: its
  /// group moves its modes); in R5 one per string (an advance). Relative: only the order counts.
  static double string_cost(const PlanString& d, JobPhase k) noexcept {
    if (k == JobPhase::advance) return 1.0;
    return d.substep ? kSubstepCost : static_cast<double>(d.modes) + kStringCost;
  }
  static constexpr double kStringCost = 16.0;  ///< a string's fixed work per pass, in modes' worth
  static constexpr double kSubstepCost = 4.0;  ///< a sub-stepped string's per pass here, in modes' worth

  /// An in-place heap sort of a[0 .. n) by `before` (a strict weak order; a total order makes it
  /// deterministic), with no allocation.
  template <class U, class Before>
  static void heap_sort(U* a, std::size_t n, Before before) noexcept PM_NONBLOCKING {
    // Sift a[i] down in the heap a[0 .. m), whose root holds the element that sorts last.
    const auto sift = [&](std::size_t i, std::size_t m) noexcept PM_NONBLOCKING {
      for (;;) {
        std::size_t top = i;
        const std::size_t l = 2 * i + 1;
        const std::size_t r = l + 1;
        if (l < m && before(a[top], a[l])) top = l;
        if (r < m && before(a[top], a[r])) top = r;
        if (top == i) return;
        const U t = a[i];
        a[i] = a[top];
        a[top] = t;
        i = top;
      }
    };
    for (std::size_t i = n / 2; i > 0; --i) sift(i - 1, n);
    for (std::size_t m = n; m > 1; --m) {
      const U t = a[0];
      a[0] = a[m - 1];
      a[m - 1] = t;
      sift(0, m - 1);
    }
  }

  /// Participant p's scratch bytes: its first granule of the scratch block.
  [[nodiscard]] std::byte* scratch_bytes(std::size_t p) noexcept {
    return reinterpret_cast<std::byte*>(scratch_block_.data()) + p * scratch_stride_;
  }

  // -- Arena arrays (carve()) -------------------------------------------------------------------------------
  std::span<PlanUnit> units_;           ///< the units: rows 0 .. rows_ - 1, then the units on no row
  std::span<PlanPiece> pieces_;         ///< every unit's pieces, unit by unit
  std::span<double> cost_;              ///< per phase kind k, per unit u: [k max_units_ + u]
  std::span<std::uint32_t> sorted_;     ///< lpt(): the units by cost
  std::span<std::uint32_t> order_;      ///< lpt(): a map's order
  std::span<std::uint8_t> owner_;       ///< lpt(): each unit's participant (< rt::JobPlan::kMaxParticipants)
  std::span<double> load_;              ///< lpt(): each participant's load so far
  std::span<std::uint32_t> starts_;     ///< lpt(): a map's shares, cap + 1 entries
  std::span<std::uint32_t> cursor_;     ///< lpt(): each share's next place in order_
  std::span<std::uintptr_t> parts_;     ///< repeats(): the parts' addresses, sorted
  std::span<rt::UnitSpec> unit_specs_;  ///< spec(): unit u owns row u
  std::span<rt::TableSpec> table_specs_;     ///< spec(): a table per JobPhase
  std::span<rt::PhaseSpec> phase_specs_;     ///< spec(): a phase per JobPhase
  std::span<rt::ClusterSpec> cluster_spec_;  ///< spec(): the one cluster
  std::span<PlanGranule> job_block_;         ///< rt::JobPlan's records and words, built at every prepare()
  std::span<PlanGranule> scratch_block_;     ///< the participants' scratch, scratch_stride_ bytes each
  std::span<JobInput> log_;                  ///< the input log
  // -- Sizes and the built plan's counts --------------------------------------------------------------------
  std::size_t max_units_ = 0;        ///< units carved per table: cost_'s stride
  std::size_t participants_ = 0;     ///< participants with scratch (the bound, once carved)
  std::size_t scratch_doubles_ = 0;  ///< doubles per participant
  std::size_t scratch_stride_ = 0;   ///< bytes per participant's scratch: whole granules
  int rows_ = 0;                     ///< build(): host rows
  int n_units_ = 0;                  ///< build(): units
  int n_pieces_ = 0;                 ///< build(): pieces
  int bank_units_ = 0;               ///< add_bank_units(): the free phase's bank units
  int lpt_units_ = 0;                ///< lpt(): its phase's units, order()'s length
  std::size_t log_used_ = 0;         ///< the input log's staged entries (inputs())
};

}  // namespace pm
