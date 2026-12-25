#pragma once
// -- Junctions / ClusterPlan: a cluster's units of work for its parallel step, and their memory -------------
// OBJECT:    one solver cluster's job plan (ADR-0003 4.2, 4.3; the P3 plan, P3.3 to P3.5): the cluster's
//            work per sample cut into units that participants claim, in tables: one unit per host row,
//            holding that row's strings as pieces in string order (a sub-range of a string run, a
//            per-bank string, a sub-stepped string), one per piece of the strings that hang on no row;
//            for a row asked to take the strings form, one per string and pass, and units between the two
//            passes that fold the row's sums; for a string split into ranges, its mode and port ranges; one
//            per host bank (its free pass) or, for a host bank split into ranges (ADR-0003 4.3's L0), its
//            mode ranges, whose port ranges and apply ranges have tables of their own; one per sub-stepped
//            group, in a table of theirs, with a place where a group's run mark and its commit's books
//            cross between the driver and the group's units; the trailing output unit, if the capacity asks
//            for one, which runs the bound hooks' output work behind the driver; each table's preferred
//            owners per participant cap (LPT on the plan's cost estimates); and the memory the cluster's
//            job needs, all carved at the cluster's init() from its capacity: the plan's records, the block
//            the job protocol's plan (rt::JobPlan) is built in at every prepare(), each participant's
//            scratch and the input log, which holds the next job's staged inputs.
// INVARIANT: every string is in exactly one piece and every piece in exactly one row unit; a row unit's
//            pieces are its row's strings in string order, a run piece covers consecutive strings
//            of one run and nothing else, every other piece one string; units 0 .. rows - 1 are the
//            host rows in order, the strings on no row follow; a row in the strings form has a piece per
//            string, and each of its host-rate strings is a unit of its own or split; every bank and
//            every string has one role; a split bank's mode ranges partition its modes and its port ranges
//            its ports, a split string's its slots (on whole blocks) and its ports, each range not
//            empty, in order; each table lists its units once, in a fixed order (lay_tables); the preferred
//            owners are a permutation of each table's units for every cap; the staged inputs' samples never
//            decrease; the plan is rebuilt by every successful prepare() and changes nothing a serial
//            step() reads (no bit of the serial step depends on it); count() and carve() take exactly
//            the same bytes, in one order.
// ENFORCED:  structural (cut_units places the strings in one loop over them in order, each in the piece
//            its row's last piece ends at, or a new one; the ranges are cut at split_at's points, which
//            rise from 0 to the count; every table is laid by one loop per kind of unit); test:
//            test_cluster_plan.cpp's "the plan's rows hold their strings in string order, as run sub-ranges,
//            per-bank and sub-stepped pieces", "strings on no row get units of their own, after the rows",
//            "the preferred owners are LPT's, a permutation for every phase and cap", "a split board's
//            ranges partition its modes and ports, the asked split clamped", "strings as units: a row in
//            the strings form, its folds, its strings' units", "a split string's ranges partition its slots
//            on whole blocks and its ports, the asked split clamped", "the sub-stepped groups are units of a
//            table of their own", "Cluster::required_bytes is exact with the job's memory, for every
//            participant bound" (the trailing unit's spec in it), "Capacity's job-path fields are checked:
//            the participant bound's sanity limit, the counts" and "a re-prepare rebuilds the plan after a
//            topology change"; test_cluster_job.cpp's "the trailing output unit gives the serial loop's
//            outputs, serial executors" and its threaded twin; property: test_cluster_plan.cpp's "binding
//            fuzz: refusals as documented, otherwise the serial twin's bits" (strings added, splits asked,
//            prepares and inits in random sequences).
// SEE:       ADR-0003 4.2 (rows, LPT), 4.3 (S1: the row phases; L0: the board's ranges; its note of
//            2026-12-21, item (e): the strings form and a string's ranges), 4.9 (the output path trailing
//            the cluster), 5.2 (the job protocol), 5.4 (elastic participation: preferred owners, re-assigned
//            at a tick), 15.4 (units of any kind the plan defines); 4.6 (the sub-stepped groups, with its
//            note of 2026-12-21); rt/job.hpp (rt::JobPlan, the protocol this plan's spec feeds); cluster.hpp
//            (Cluster::prepare(), which builds the plan; set_bank_ranges, set_string_units and
//            set_string_ranges; the Capacity fields that size it); cluster_job.hpp (the job that runs it),
//            multi_cluster_job.hpp (a job of several clusters' plans);
//            modal_bank.hpp and string_layout.hpp (the range forms a split bank's and a split string's units
//            call).
//
// What a plan is. A cluster steps its parts one sample at a time (cluster.hpp's phase table). The
// parallel step (ADR-0003 4.3's schedule S1) keeps the solver serial on the audio thread and shares
// the strings' passes, the banks' passes and the sub-stepped groups' work out to the participants of
// a job:
//
//   phase  JobPhase       table       per unit
//   G0     group_begin    groups      a sub-stepped group's begin: idle relation or first run
//   R1     free           free        a row: in string order, each of its strings' free pass and hybrid
//                                     terms, its free reaction chained onto R0H of the row; a whole host
//                                     bank's free pass; a split bank's mode range of its free pass; a
//                                     string's free pass and hybrid terms (the strings form); a split
//                                     string's mode range of its free pass
//   R1b    free_ports     free_ports  a port range of a split bank's, or a split string's, free pass
//   R1c    free_folds     folds       a row in the strings form: its split strings' hybrid terms, and
//                                     every string's free reaction chained onto R0H of the row
//   runs   group_run      groups      a marked group's run, in each pass that marks several (else nothing)
//   R3     apply          apply       a row: in string order, each dashpot effort, its reaction chained
//                                     onto the board's row effort and, in the row form, its modal pass
//   R4s    apply_strings  strings     a string's modal pass (the strings form); a split string's mode
//                                     range of it
//   B4a    apply_modes    modes       a split bank's mode range of its apply (plain jobs)
//   B4b    apply_ports    ports       a split bank's port range of its apply (plain jobs)
//   R5     advance        advance     a row: its strings' boundaries advanced onto their host port's end
//                                     flow; a split string's port range of its modal pass
//   G6     group_commit   groups      a sub-stepped group's commit, its books into the group's place
//
// (The units' work and the serial steps between the phases are the job path's, cluster_job.hpp.)
//
// A unit is the work one participant does in one phase: on one row, one string, one bank, one range or
// one group. For the strings, rows are the natural cut: every reduction of their passes (the row's R0H
// chain, the board's effort at the row) runs over one row's strings in string order (ADR-0003 2.2), so a
// unit that holds a whole row runs each chain whole, in its source order, wherever it runs: the bits do not
// depend on who runs which unit. Strings that hang on no row touch no chain; each of their pieces is a unit
// of its own.
//
// Tables and phases. A phase kind runs the units of one table (job_table), and the job protocol keeps
// one claim word per unit of a table and one preference map per table and cap (rt::JobPlan). Each phase but
// the groups' has a table of its own, so that each has preferred owners of its own (their costs differ: R5
// is one advance per string). A table is a list of tasks (PlanTask): what its unit u works on, a row, a
// bank, a string, a range or a group, by its index; build() lays every table, kind after kind, in one
// place (lay_tables).
//
// Why a host bank's free pass is an R1 unit. Every bank's free pass must run before the host
// elimination reads the free flows, and each touches its own bank alone (its state, its known
// efforts' row), so the passes may run in any order and anywhere. A host bank (a board: hundreds
// of modes and every host port) costs as much as several rows, so it gets a unit of its own in R1,
// beside the rows; the other banks (a hammer's one mode, a plate held by a junction) cost less than
// a claim and run serially on the driver before the elimination. Their bits are the same either way.
// The free phase's table never holds more row, whole-bank and string units than the capacity's room for a
// unit per host row and per string: a host bank holds at least one string, on a row; if that row is a unit,
// the string has none of its own, and if the row is in the strings form, the row has none in R1.
//
// A split bank: its passes in ranges (ADR-0003 4.3's L0; the P3 plan, P3.4). A board of thousands of
// modes is one unit too many for one participant per sample, so its passes can be cut into units
// (Cluster::set_bank_ranges asks how many; Capacity::mode_ranges and port_ranges carve the room):
// mode ranges, each the per-mode work over its modes (its free increments; its state update), and
// port ranges, each its ports' sums over every mode and their elements, a phase after the mode
// ranges, which store what the sums read (ModalBank's "generic range form"). Only a host bank on the
// generic path splits (more than four ports: the range form is the generic path's; a host, whose
// sleep prepare() refuses and locks: the range form requires the bank awake). Its mode ranges join the
// rows in R1, since nothing a row's unit touches is the bank's; its port ranges follow in R1b, before
// X2 reads the free flows. In B4 the driver keeps the solved efforts (apply_ranges_begin), then B4a's
// mode ranges and B4b's port ranges run; an audited job runs the apply whole on the driver, since its
// dissipation is one chain over the modes in mode order. The split asked for is clamped to the bank's
// modes and ports, so every range holds at least one; split_at spreads them evenly.
//
// The strings form: a row's strings as units (ADR-0003 15.4; 4.3's note of 2026-12-21, item (e)). A row
// is a coarse unit where few rows carry many modes (one long string on a row is that row's whole cost).
// A row asked to take the strings form (Cluster::set_string_units, through any of its strings) has a unit
// per host-rate string for the two passes over the modes, its free pass with its hybrid terms (R1) and its
// modal pass (R4s), and two units of its own between them that fold the row's sums, each chain whole in
// string order with the row form's multiply-adds: R1c's, the free reactions onto R0H of the row, once every
// string's R0 is known (after R1's count, and R1b's); and R3's, each string's dashpot effort and reaction,
// chained onto the board's row effort, before any of their modes moves. Why the reactions may all come
// first: a string's reaction reads its free terms, its interior efforts and its boundary's change delta,
// which no string's modal pass writes. So the strings form gives the row form's bits, at the price of a
// unit per string and pass and of two phases more per sample, R1c and R4s. A sub-stepped string on such a
// row has no unit here (its group moves its modes); the folds read its terms in its place. The default is
// the row form, and the piano's plan keeps it: the strings form is for the instruments whose rows are long.
//
// A split string: its passes in ranges (the note's item (e); the P3 plan's question 4(e)). A string of
// hundreds of modes is still one unit too many, so any host-rate string can be split as a bank is
// (Cluster::set_string_ranges; the same room, Capacity::mode_ranges and port_ranges): its mode ranges in R1
// and R4s, its port ranges in R1b and R5, and its string-wide work, the hybrid terms and the efforts row,
// in its row's folds, so its row takes the strings form; a split string on no row has folds of its own (one
// string, no chain). R5 holds the port ranges beside the boundaries' advance because neither touches what
// the other does, and X6 reads the end flows after R5's count. Which range form a string takes follows the
// path prepare() chose for it: a string of a run its layout's segment units, over its padded slots
// (string_layout.hpp); a per-bank string of one to four ports its bank's, over its modes; one of five ports
// or more the generic range form a board takes. The kernels of the first two require a range to start on a
// whole block of their chunk (8 slots for one or two ports, 4 for three or four), so the cuts fall between
// blocks; the split asked for is clamped to the string's blocks (its modes on the generic path) and ports.
// A string whose bank holds one-port elements is not split, whatever its ports (the fused range forms step
// none): it stays a unit of its own. In an audited job a split string's free pass is split as in a plain
// one, and its modal pass runs whole in its first mode range's unit, its dissipation one chain in mode order.
//
// The groups' units (ADR-0002 6; ADR-0003 4.6 with its note of 2026-12-21, 4.3(a)). A sub-stepped
// group (a key: its strings in both polarizations and its hammer, stepped K times per sample) is one
// unit in each of its three phases, not cut by rows: its begin and commit span the rows of both
// polarizations, and its contacts' compressions mix them. Each writes its own group alone. What
// crosses groups stays on the driver, in group order: each pass's decisions (which groups run again),
// the host solve after the runs, and the fold of the commits' books into the audit. The driver and the
// units meet in the group's place (PlanGroup): the driver marks the groups a pass runs, every group is
// a unit of the pass, and an unmarked one's returns at once; a commit leaves its books there. A phase
// opens only for two groups or more (two marked ones, for the runs): one alone would gain nothing from a
// phase, so the driver runs it.
//
// The trailing output unit (ADR-0003 4.9). What an assembly does with a sample after its step (the FDN
// tail, the mics' sums over every board mode, the casts) feeds nothing back into the cluster, so a
// participant can do it behind the driver, off the critical path: Capacity::trailing_units 1 puts a
// sub-block unit of the protocol's trailing kind (rt::SubBlockKind) in the plan, and a hooks type with a
// trail (TrailingJobHooks) has it called once per sample of the job, in sample order, each after the
// driver has ended that sample (at_sample_end's writes are the capture trail reads, and the protocol's
// captured word publishes them). The driver steps on meanwhile, so trail reads what the hooks captured
// for its sample, never the cluster or its banks. When every sample's trail is done, participant 0
// calls the hooks' after_job once, before run_job returns, where work that must follow the job's
// samples in order on one thread belongs. The block returns when both are done: no latency is added.
// With one participant the trail runs after the driver's last sample, for every sample in order.
//
// Pieces. A row's strings, in string order, are cut where their path changes: string runs
// (string_layout.hpp: consecutive strings on consecutive segments of one layout, advanced by one
// segmented pass) can be advanced on any sub-range of segments with the same bits as the whole run
// (each segment's arithmetic touches that segment only), so the strings of one run that sit next to
// each other in string order on one row form one piece; a per-bank string and a sub-stepped string
// (substep.hpp: its modes live in its group's fast cluster) are a piece each, and so is every string of a
// row in the strings form, and a string on no row that was asked to be a unit or split. Each string keeps
// the path prepare() chose: the run and the per-bank path agree only up to the sign of a zero sum, so a
// string never switches.
//
// Preferred owners (ADR-0003 4.2 and 5.4: LPT, longest processing time first). Which participant
// runs which unit changes no bit, only time. For each table and each participant cap 1 .. the bound,
// the plan sorts the units by their cost estimate, longest first, and gives each to the participant
// with the least work so far; each participant then tries its own units first (the job protocol's
// preference maps, rt::JobPlan::set_preference) and helps with the others after. The estimates are
// rough and relative (a string's modes plus a fixed overhead in its passes, R1, R3 in the row form and R4s;
// in the strings form's folds the overhead alone, or in R1c, for a string that is not split, one; a string's
// advance in R5, one; a whole host bank's modes times its ports plus one, its free pass's multiply-adds; a
// mode range's modes; a port range's ports times its bank's modes or its string's slots, a sixteenth of it in
// R5, beside the advances; a group's modes times its K, a run's mode steps): they only order the units of
// one table. Cluster::set_job_preference replaces a map at any tick, when sleep or dampers change the costs.
//
// Its memory. A cluster carves every array at init() from its Capacity and keeps no arena after it
// (cluster.hpp), so everything its job will need is carved then, for the most the capacity allows:
// the units (a row each, a string each for the strings on no row), the pieces (a string each), a
// place per bank and per string (the split asked for, its role), the mode and port ranges, a place per
// sub-stepped group (on 128-byte granules of its own: the groups' units write there side by
// side), the trailing unit's spec, the tables' tasks with their cost estimates and the LPT scratch, the
// spec's arrays, and the block rt::JobPlan carves its records and protocol words from at every prepare()
// (SubArena over it: the words zeroed, the maps reset), sized by rt::JobPlan::required_bytes of the largest
// plan the capacity can make. Then each participant's scratch, on 128-byte granules of its own, and the
// input log.
//
// Not here: the job itself (cluster_job.hpp: the driver, the units' work, binding); a job of several
// clusters, which puts several of these plans into one (multi_cluster_job.hpp); the protocol (rt/job.hpp);
// the units' arithmetic on a split bank or string (modal_bank.hpp and string_layout.hpp: their range forms)
// and on a group (cluster_substep.hpp); what a trailing unit's hooks do (the assemblies').

#include <cstddef>
#include <cstdint>
#include <new>
#include <span>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsm {

// ===========================================================================================================
// The plan's vocabulary: phase kinds, tables, pieces, units, banks, inputs
// ===========================================================================================================

/// The phase kinds of a cluster's job (the overview's table, ADR-0003 4.3's S1). The value is the phase's
/// kind in the job protocol's tickets; each runs the units of one table (job_table).
enum class JobPhase : std::uint8_t {
  free = 0,           ///< R1: the free passes and hybrid terms, each row's R0H chain; the whole host banks'
                      ///< free passes; the split banks' and strings' mode ranges of theirs
  apply = 1,          ///< R3: the dashpot efforts, the reactions onto each row's board effort, the modal
                      ///< passes of the rows in the row form
  advance = 2,        ///< R5: the boundary advance; the split strings' port ranges of their modal passes
  free_ports = 3,     ///< R1b: the split banks' and strings' port ranges of their free passes
  apply_modes = 4,    ///< B4a: the split banks' mode ranges of their applies (plain jobs)
  apply_ports = 5,    ///< B4b: the split banks' port ranges of their applies (plain jobs)
  group_begin = 6,    ///< G0: the sub-stepped groups' begin (two groups or more)
  group_run = 7,      ///< the marked groups' runs of one pass (a pass that marks two or more)
  group_commit = 8,   ///< G6: the sub-stepped groups' commit (two groups or more)
  free_folds = 9,     ///< R1c: the split strings' hybrid terms, and the R0H chains of the rows in the strings
                      ///< form
  apply_strings = 10  ///< R4s: the modal passes of the strings that are units, and the split strings' mode
                      ///< ranges of theirs
};
/// The phase kinds of a cluster's job (JobPhase's eleven).
inline constexpr int kJobPhases = 11;
/// The group_run phases one sample opens at most: a pass past them runs its marked groups on the
/// driver. SubstepGroup::kMaxPasses: the reruns fit in the first P_max - 1 passes and the groups found
/// closable at the P_max-th solve in the P_max-th, so past them run only groups found closable later
/// still (cluster_substep.hpp's "Runs and passes"; test_cluster_job.cpp's late starts reach both).
inline constexpr int kJobRunPhases = 4;
/// The phases one sample opens at most (rt::ClusterSpec::max_phases_per_sample): every kind once, the
/// runs up to kJobRunPhases times.
inline constexpr int kJobPhasesPerSample = kJobPhases - 1 + kJobRunPhases;

/// The unit tables of a cluster's job (the overview's "Tables and phases"). The value is the table's
/// index in the job protocol's plan; each has preferred owners of its own per cap. Units of several kinds
/// stand in the order listed (ClusterPlan::lay_tables).
enum class JobTable : std::uint8_t {
  free = 0,        ///< R1's: the row units in the row form, the whole host banks, the split banks' mode
                   ///< ranges, the strings that are units, the split strings' mode ranges
  apply = 1,       ///< R3's: every row unit
  advance = 2,     ///< R5's: every row unit, the split strings' port ranges
  ports = 3,       ///< B4b's: the split banks' port ranges, bank by bank
  modes = 4,       ///< B4a's: the split banks' mode ranges, bank by bank
  groups = 5,      ///< G0's, the runs' and G6's: the sub-stepped groups, in group order
  free_ports = 6,  ///< R1b's: the split banks' port ranges, the split strings'
  folds = 7,       ///< R1c's: the row units in the strings form
  strings = 8,     ///< R4s's: the strings that are units, the split strings' mode ranges
};
/// The unit tables of a cluster's job (JobTable's nine).
inline constexpr int kJobTables = 9;

/// The table whose units phase kind k runs.
[[nodiscard]] constexpr JobTable job_table(JobPhase k) noexcept {
  switch (k) {
    case JobPhase::free:
      return JobTable::free;
    case JobPhase::apply:
      return JobTable::apply;
    case JobPhase::advance:
      return JobTable::advance;
    case JobPhase::free_ports:
      return JobTable::free_ports;
    case JobPhase::apply_ports:
      return JobTable::ports;
    case JobPhase::apply_modes:
      return JobTable::modes;
    case JobPhase::group_begin:
    case JobPhase::group_run:
    case JobPhase::group_commit:
      return JobTable::groups;
    case JobPhase::free_folds:
      return JobTable::folds;
    case JobPhase::apply_strings:
      return JobTable::strings;
  }
  return JobTable::free;  // unreachable: every kind is listed
}

/// What one unit of a table works on (PlanTask::index says which one).
enum class TaskKind : std::uint8_t {
  row,           ///< a row unit (ClusterPlan::unit): a host row's strings, or a piece of those on no row
  bank,          ///< a whole host bank
  bank_range,    ///< a split bank's range: mode_range, or in a table of ports port_range
  string,        ///< a string that is a unit of its own
  string_range,  ///< a split string's range: string_mode_range, or in a table of ports string_port_range
  group,         ///< a sub-stepped group
};
/// One unit of a table: what it works on.
struct PlanTask {
  TaskKind kind = TaskKind::row;  ///< the kind of thing
  std::int32_t index = 0;         ///< which: the row unit, the bank, the range, the string or the group
};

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

/// One row unit: a host row's strings, or a piece of the strings on no row. Its pieces are
/// ClusterPlan::pieces(u), in string order.
struct PlanUnit {
  int row = -1;          ///< the host row it owns (0 .. rows - 1), or -1: strings on no row
  int first_piece = 0;   ///< its first piece in the plan's piece array
  int pieces = 0;        ///< its pieces (0: a host row that carries no string, such as a junction's)
  bool strings = false;  ///< in the strings form: its strings are units or split, and the unit itself is its
                         ///< folds (R1c's, R3's) and its advance (R5's), with no task in R1
};

/// What the plan needs to know of one string (the cluster fills it from its slot).
struct PlanString {
  int row = -1;          ///< its host row, -1 on none (an unattached string)
  int run = -1;          ///< its run, -1 on the per-bank path or sub-stepped
  bool substep = false;  ///< a sub-stepped string (its group's fast cluster moves its modes)
  int modes = 0;         ///< its modes (the cost estimate's), 0 for a sub-stepped string here
  int ports = 0;         ///< its bank's ports, beta's included (its port ranges' extent)
  int slots = 0;         ///< its mode ranges' extent: a run string's padded slots, else its modes
  int block = 1;         ///< the slots its mode ranges are cut on multiples of: its kernels' chunk, or 1 on
                         ///< the generic path
  bool splits = false;   ///< it may be split: host-rate, and no one-port element on its bank
};

/// How a cluster's job steps one string (the overview's "The strings form" and "A split string";
/// ClusterPlan::build, at every prepare()).
enum class StringRole : std::uint8_t {
  row,      ///< in its row unit: its free pass in R1, its reaction and modal pass in R3
  unit,     ///< a unit of its own in R1 and R4s, its row's two folds between them
  split,    ///< its mode ranges units of R1 and R4s, its port ranges of R1b and R5; its string-wide work in
            ///< its row unit's folds
  substep,  ///< sub-stepped: its group moves its modes; its row unit reads its terms
};

/// One string's place in the plan: what was asked for it (Cluster::set_string_units, set_string_ranges),
/// kept from one prepare() to the next until the cluster's next init(), and what the last build made of it.
struct PlanStringPlace {
  int mode_ranges = 1;                ///< mode ranges asked for, >= 1 (with port_ranges 1: not split)
  int port_ranges = 1;                ///< port ranges asked for, >= 1
  bool unit = false;                  ///< asked to be a unit of its own (its row then in the strings form)
  StringRole role = StringRole::row;  ///< the built plan's role
};

/// How a cluster's job runs one bank's passes (the overview; ClusterPlan::build, at every prepare()).
enum class BankRole : std::uint8_t {
  driver,  ///< both on the driver: its free pass in X2, its apply in B4 (a bank that hosts no string)
  whole,   ///< its free pass one unit of R1, its apply on the driver in B4 (a host bank, not split)
  split,   ///< R1's mode ranges and R1b's port ranges; in B4 the driver's apply_ranges_begin, then B4a's
           ///< mode ranges and B4b's port ranges (a plain job), or its whole apply (an audited one)
};

/// One bank's place in the plan: the split asked for (Cluster::set_bank_ranges), kept from one
/// prepare() to the next until the cluster's next init(), and what the last build made of it.
struct PlanBank {
  int mode_ranges = 1;               ///< mode ranges asked for, >= 1 (with port_ranges 1: not split)
  int port_ranges = 1;               ///< port ranges asked for, >= 1
  BankRole role = BankRole::driver;  ///< the built plan's role
};

/// What the plan needs to know of one bank to place it (the cluster fills it from its slots).
struct PlanBankInfo {
  bool host = false;     ///< a string hangs on it (prepare() refuses sleep on a host bank and locks it)
  bool generic = false;  ///< on ModalBank's generic path (more than four ports), which has the range form
  int modes = 0;         ///< its modes
  int ports = 0;         ///< its ports
};

/// One range unit of a split bank or string: its modes [begin, end) (a mode range; a run string's padded
/// slots) or its ports [begin, end) (a port range), never empty.
struct PlanRange {
  int part = 0;   ///< the bank's or the string's index in the cluster (which of the two: the list it is in)
  int begin = 0;  ///< its first mode or port
  int end = 0;    ///< one past its last
};

/// A sub-stepped group's place in the plan: what the driver and the group's units hand each other
/// inside a sample. On a sharing granule of its own (128 bytes): several groups' units write theirs at
/// once. The completion counts order the hand-overs (the driver writes a mark before it opens the runs'
/// phase, a unit its books before its count).
struct alignas(rt::kSharingGranule) PlanGroup {
  SubstepBooks books;  ///< its commit's audit terms and failure (G6's unit; the driver folds them)
  bool run = false;    ///< it runs in the pass being opened (the driver's mark; the group_run units read it)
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
/// nothing. A hooks type has these three member templates; the driver calls them on the participant that
/// runs it (participant 0; in a job of several clusters, for every cluster but the first, whichever claimed
/// its driver: multi_cluster_job.hpp), with the job's sample index (0 .. samples - 1) and the job's Audit,
/// statically (Hooks is a template parameter of the driver): at_sample_begin before anything else of the
/// sample, after_tail and then at_sample_end after all of it, where the serial process() of an assembly
/// runs its catch, its outputs and its balance around step(). An assembly binds its own
/// (Cluster::bind_executor). A hooks type may also have a trailing output unit's two members
/// (TrailingJobHooks).
struct NoJobHooks {
  /// Before the sample: nothing.
  template <bool Audit>
  void at_sample_begin(int /*sample*/) noexcept BDSM_NONBLOCKING {}
  /// After the sample's tail and tick: nothing.
  template <bool Audit>
  void after_tail(int /*sample*/) noexcept BDSM_NONBLOCKING {}
  /// At the sample's end: nothing.
  template <bool Audit>
  void at_sample_end(int /*sample*/) noexcept BDSM_NONBLOCKING {}
};

/// A hooks type whose cluster's jobs run a trailing output unit (the overview's "The trailing output
/// unit"; Capacity::trailing_units 1): besides the per-sample hooks (NoJobHooks shows them),
///   template <bool Audit> void trail(int sample)       the job's sample `sample`, in sample order, on
///       whichever participant claimed the unit, after the driver has ended that sample
///       (at_sample_end); it reads what the hooks captured, never the cluster, which steps on;
///   template <bool Audit> void after_job(int samples)  once, on participant 0, after every sample's
///       trail, before the job's end;
/// both noexcept and nonblocking (BDSM_NONBLOCKING).
template <class Hooks>
concept TrailingJobHooks = requires(Hooks& h, int k) {
  { h.template trail<true>(k) } noexcept;
  { h.template trail<false>(k) } noexcept;
  { h.template after_job<true>(k) } noexcept;
  { h.template after_job<false>(k) } noexcept;
};
/// Whether a type may be derived from to look its members' names up, as NamesATrail does and
/// assembly_process.hpp's NamesSteps. Not a union or a final class, which nothing derives from, nor a class
/// with a virtual destructor: a derived class's overrides it, which a final, private or deleted one forbids.
template <class C>
concept NamesCanBeSeen = std::is_class_v<C> && !std::is_final_v<C> && !std::has_virtual_destructor_v<C>;
/// The names of a trailing unit's two members, for NamesATrail to look up beside a hooks type's own.
struct TrailNames {
  int trail;      ///< the name trail
  int after_job;  ///< the name after_job
};
/// A hooks type's members and TrailNames' in one class, which nothing makes an object of: a name both have is
/// ambiguous here, whatever Hooks, const or not, calls by it (a template or not, its parameters, its access).
template <class Hooks>
struct HooksBesideTrailNames : std::remove_cv_t<Hooks>, TrailNames {
 protected:
  /// Declared alone, never defined: an implicit one would be public, which draws a warning where Hooks has
  /// virtual functions (an interface, its own destructor protected).
  ~HooksBesideTrailNames();
};
/// A hooks type with a member named trail or after_job: in any form where NamesCanBeSeen, else one that can
/// be called as TrailingJobHooks calls it.
template <class Hooks>
concept NamesATrail = requires(Hooks& h, int k) { h.template trail<false>(k); } ||
                      requires(Hooks& h, int k) { h.template after_job<false>(k); } ||
                      (NamesCanBeSeen<Hooks> && (!requires { &HooksBesideTrailNames<Hooks>::trail; } ||
                                                 !requires { &HooksBesideTrailNames<Hooks>::after_job; }));
/// A hooks type that names neither a trail nor an after_job, or has both as TrailingJobHooks has them. One in
/// between (one of the two missing, not a template on Audit, not callable with a sample, not noexcept) has no
/// trailing unit, and its trail would never run: Cluster::bind_executor refuses it at compile time, as far as
/// NamesATrail sees it.
template <class Hooks>
concept TrailsAsDocumented = TrailingJobHooks<Hooks> || !NamesATrail<Hooks>;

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
/// init() (carve) and filled at every successful prepare() (build, lpt, spec), off the audio thread, as
/// the tests read them. A job reads the built records (the units, the pieces, the ranges, the tables'
/// tasks) on every participant; the input log is the audio thread's: the cluster's staging calls
/// append to it between jobs, its driver reads it and the job's end clears it (the driver on the
/// participant that runs it, the rest participant 0, in that order), and each participant's scratch is its
/// own.
class ClusterPlan {
 public:
  /// The counts its memory is carved for, from the cluster's capacity (Cluster::plan_sizes).
  struct Sizes {
    std::size_t participants = 0;  ///< the participant bound (Capacity::max_participants), >= 1
    std::size_t rows = 0;          ///< host rows at most (Capacity::host_ports)
    std::size_t strings = 0;       ///< strings at most (Capacity::strings): the most pieces, a place each
    std::size_t banks = 0;         ///< banks at most (Capacity::banks): a place each
    std::size_t parts = 0;         ///< banks and strings at most: the one-part-one-use check's scratch
    /// Row units at most: a unit per host row and per string (the whole host banks' units of the free
    /// table and the strings' fit in it too: the overview's "Why a host bank's free pass is an R1 unit").
    std::size_t units = 0;
    std::size_t mode_ranges = 0;   ///< mode ranges at most, the split banks' and strings' together
                                   ///< (Capacity::mode_ranges)
    std::size_t port_ranges = 0;   ///< port ranges at most, theirs together (Capacity::port_ranges)
    std::size_t string_units = 0;  ///< strings that are units of their own or split, at most
                                   ///< (Capacity::string_units)
    std::size_t groups = 0;        ///< sub-stepped groups at most (Capacity::substep_groups)
    std::size_t trailing = 0;      ///< trailing output units (Capacity::trailing_units): 0 or 1
    std::size_t scratch = 0;       ///< doubles of scratch per participant (Capacity::participant_scratch)
    std::size_t log = 0;           ///< input log entries (Capacity::input_log, or its default)
  };

  /// The units of table t at most for z: the row units, with the ranges and the strings that join them (a
  /// split string counts against string_units, so without that room no table holds a string's range).
  [[nodiscard]] static constexpr std::size_t most_units(const Sizes& z, JobTable t) noexcept {
    const std::size_t string_modes = z.string_units > 0 ? z.mode_ranges : 0;
    const std::size_t string_ports = z.string_units > 0 ? z.port_ranges : 0;
    switch (t) {
      case JobTable::free:
        return z.units + z.mode_ranges;
      case JobTable::apply:
        return z.units;
      case JobTable::advance:
        return z.units + string_ports;
      case JobTable::ports:
      case JobTable::free_ports:
        return z.port_ranges;
      case JobTable::modes:
        return z.mode_ranges;
      case JobTable::groups:
        return z.groups;
      case JobTable::folds:
        return z.string_units;
      case JobTable::strings:
        return z.string_units + string_modes;
    }
    return 0;  // unreachable: every table is listed
  }
  /// The units of the largest table z allows: the tasks' and the cost estimates' stride, and what
  /// rt::JobPlan's per-table bound (kMaxEntries) must take (Cluster::storage_bytes checks it).
  [[nodiscard]] static constexpr std::size_t max_table_units(const Sizes& z) noexcept {
    std::size_t most = 0;
    for (int t = 0; t < kJobTables; ++t) {
      const std::size_t n = most_units(z, static_cast<JobTable>(t));
      if (n > most) most = n;
    }
    return most;
  }

  /// The largest plan the counts allow, as the job protocol counts it: one cluster, its kJobTables
  /// tables at their most (most_units), its kJobPhases phases, its trailing units as sub-block units.
  [[nodiscard]] static constexpr rt::JobPlan::Shape job_shape(const Sizes& z) noexcept {
    rt::JobPlan::Shape s;
    s.clusters = 1;
    s.tables = kJobTables;
    for (int t = 0; t < kJobTables; ++t) s.units += most_units(z, static_cast<JobTable>(t));
    s.phases = kJobPhases;
    s.subblocks = z.trailing;
    s.max_table_units = max_table_units(z);
    s.sample_units = 0;
    s.max_participants = static_cast<int>(z.participants);
    return s;
  }
  /// Granules of the block rt::JobPlan is built in: its required_bytes for the largest plan, rounded up.
  [[nodiscard]] static constexpr std::size_t job_granules(const Sizes& z) noexcept {
    return (rt::JobPlan::required_bytes(job_shape(z)) + sizeof(PlanGranule) - 1) / sizeof(PlanGranule);
  }
  /// Granules of one participant's scratch: its doubles, rounded up to whole granules, by the doubles a
  /// granule holds: their bytes (z.scratch sizeof(double)) could pass a 32-bit std::size_t and wrap to a
  /// few granules before the byte sum's check sees them (firmware_smoke.cpp checks it on the M7).
  [[nodiscard]] static constexpr std::size_t scratch_granules(const Sizes& z) noexcept {
    constexpr std::size_t kDoubles = sizeof(PlanGranule) / sizeof(double);
    return z.scratch / kDoubles + (z.scratch % kDoubles != 0 ? 1 : 0);
  }

  /// Every allocation carve() makes for z, in its order, added to `sum` (Cluster's checked byte sum:
  /// sum.template add<U>(a, b, times) adds times blocks of a b objects of U as Arena::bytes_for counts
  /// them, granule padding included). Keep the two in step: Cluster::required_bytes is exact.
  template <class Sum>
  static constexpr void count(Sum& sum, const Sizes& z) noexcept {
    const std::size_t mt = max_table_units(z);
    sum.template add<PlanUnit>(z.units);                  // row units
    sum.template add<PlanPiece>(z.strings);               // pieces
    sum.template add<PlanBank>(z.banks);                  // banks: the split asked for, the role
    sum.template add<PlanStringPlace>(z.strings);         // strings: the same, and whether a unit
    sum.template add<PlanRange>(z.mode_ranges);           // the split banks' mode ranges, then the strings'
    sum.template add<PlanRange>(z.port_ranges);           // and their port ranges
    sum.template add<PlanGroup>(z.groups);                // the sub-stepped groups' places
    sum.template add<PlanTask>(mt, kJobTables);           // the tables: their units' tasks
    sum.template add<double>(mt, kJobTables);             // cost estimates, per table
    sum.template add<std::uint32_t>(mt, 1, 2);            // LPT: the sorted units, a map's order
    sum.template add<std::uint8_t>(mt);                   // LPT: each unit's owner
    sum.template add<double>(z.participants);             // LPT: each participant's load
    sum.template add<std::uint32_t>(z.participants + 1);  // LPT: a map's shares
    sum.template add<std::uint32_t>(z.participants);      // LPT: each share's cursor
    sum.template add<std::uintptr_t>(z.parts);            // the parts' addresses (one part, one use)
    sum.template add<rt::UnitSpec>(mt);                   // the spec: units, tables, phases, cluster
    sum.template add<rt::TableSpec>(kJobTables);
    sum.template add<rt::PhaseSpec>(kJobPhases);
    sum.template add<rt::ClusterSpec>(1);
    sum.template add<rt::SubBlockSpec>(z.trailing);
    sum.template add<PlanGranule>(job_granules(z));                      // rt::JobPlan's block
    sum.template add<PlanGranule>(z.participants, scratch_granules(z));  // the participants' scratch
    sum.template add<JobInput>(z.log);                                   // the input log
  }

  /// Carve everything count() counts, in its order (the cluster's init(), after its own arrays). On a
  /// failed allocation the arena's failed() is set and the cluster forgets the carving
  /// (Cluster::init). Every bank's and every string's place starts not split and in its row (PlanBank's
  /// and PlanStringPlace's defaults, as Arena::alloc constructs its objects), and each participant's scratch
  /// is value-initialized as doubles, one object at a time as Arena::alloc constructs its objects. Plan
  /// time.
  void carve(Arena& a, const Sizes& z) noexcept {
    const std::size_t mt = max_table_units(z);
    units_ = a.alloc<PlanUnit>(z.units);
    pieces_ = a.alloc<PlanPiece>(z.strings);
    banks_ = a.alloc<PlanBank>(z.banks);
    strings_ = a.alloc<PlanStringPlace>(z.strings);
    mode_ranges_ = a.alloc<PlanRange>(z.mode_ranges);
    port_ranges_ = a.alloc<PlanRange>(z.port_ranges);
    groups_ = a.alloc<PlanGroup>(z.groups);
    tasks_ = a.alloc<PlanTask>(mt * kJobTables);
    cost_ = a.alloc<double>(mt * kJobTables);
    sorted_ = a.alloc<std::uint32_t>(mt);
    order_ = a.alloc<std::uint32_t>(mt);
    owner_ = a.alloc<std::uint8_t>(mt);
    load_ = a.alloc<double>(z.participants);
    starts_ = a.alloc<std::uint32_t>(z.participants + 1);
    cursor_ = a.alloc<std::uint32_t>(z.participants);
    parts_ = a.alloc<std::uintptr_t>(z.parts);
    unit_specs_ = a.alloc<rt::UnitSpec>(mt);
    table_specs_ = a.alloc<rt::TableSpec>(kJobTables);
    phase_specs_ = a.alloc<rt::PhaseSpec>(kJobPhases);
    cluster_spec_ = a.alloc<rt::ClusterSpec>(1);
    trailing_spec_ = a.alloc<rt::SubBlockSpec>(z.trailing);
    job_block_ = a.alloc<PlanGranule>(job_granules(z));
    const std::size_t sg = scratch_granules(z);
    scratch_block_ = a.alloc<PlanGranule>(z.participants * sg);
    log_ = a.alloc<JobInput>(z.log);
    max_units_ = mt;
    string_room_ = z.string_units;
    participants_ = scratch_block_.size() == z.participants * sg ? z.participants : 0;
    scratch_doubles_ = z.scratch;
    scratch_stride_ = sg * sizeof(PlanGranule);
    // Each participant's scratch as doubles, constructed as Arena::alloc constructs its objects; the
    // block's bytes were zeroed by alloc's value-initialization.
    for (std::size_t p = 0; p < participants_; ++p)
      for (std::size_t i = 0; i < scratch_doubles_; ++i)
        ::new (static_cast<void*>(scratch_bytes(p) + i * sizeof(double))) double();
    unbuild();
    log_used_ = 0;
  }

  /// Every view dropped (the cluster's uninitialized state: Cluster::reset_uninitialized).
  void forget() noexcept { *this = ClusterPlan{}; }

  // =========================================================================================================
  // Plan time: the splits asked for, the build, the preferred owners, the spec
  // =========================================================================================================

  /// Ask for bank `bank`'s passes split into `mode_ranges` mode ranges and `port_ranges` port ranges
  /// (both >= 1; 1 and 1: not split), for the builds to come (Cluster::set_bank_ranges).
  /// False, changing nothing, for a count below 1 or a negative bank, and when the splits asked of
  /// every bank and string would pass the room carved for ranges (each split part's asked mode ranges
  /// summed against Sizes::mode_ranges, its port ranges against Sizes::port_ranges), so that a build never
  /// runs out of range room: a build clamps each split to the part's modes and ports, never above what was
  /// asked. A bank past the places carve() made (every bank of a cluster with no job path) has no split to
  /// keep: not split is true, a split false. Plan time, O(banks + strings).
  bool ask_ranges(int bank, int mode_ranges, int port_ranges) noexcept {
    if (bank < 0 || mode_ranges < 1 || port_ranges < 1) return false;
    const auto b = static_cast<std::size_t>(bank);
    if (b >= banks_.size()) return mode_ranges == 1 && port_ranges == 1;
    PlanBank& place = banks_[b];
    return ask_split(place.mode_ranges, place.port_ranges, mode_ranges, port_ranges);
  }
  /// Ask for string `string`'s passes split so (Cluster::set_string_ranges): ask_ranges for a string. A
  /// split also counts against the room for strings that are units or split (Sizes::string_units), which the
  /// strings' rows decide, so build() checks it; false here when there is none at all.
  bool ask_string_ranges(int string, int mode_ranges, int port_ranges) noexcept {
    if (string < 0 || mode_ranges < 1 || port_ranges < 1) return false;
    const auto s = static_cast<std::size_t>(string);
    const bool split = mode_ranges != 1 || port_ranges != 1;
    if (s >= strings_.size() || (split && string_room_ == 0)) return !split;
    PlanStringPlace& place = strings_[s];
    return ask_split(place.mode_ranges, place.port_ranges, mode_ranges, port_ranges);
  }
  /// Ask for string `string` to be a unit of its own, or no longer (Cluster::set_string_units): its row
  /// then takes the strings form, with every host-rate string on it. False, changing nothing, for a
  /// negative string, and to ask it where there is no room for any (Sizes::string_units 0; build() checks
  /// how many the rows make). Plan time, O(1).
  bool ask_string_unit(int string, bool unit) noexcept {
    if (string < 0) return false;
    const auto s = static_cast<std::size_t>(string);
    if (s >= strings_.size() || (unit && string_room_ == 0)) return !unit;
    strings_[s].unit = unit;
    return true;
  }

  /// Build the plan of `strings` strings on `rows` host rows, `banks` banks and `groups` sub-stepped groups
  /// (prepare(), after the runs and the host rows are built), from the splits asked for:
  /// string_info(s) gives string s's PlanString, bank_info(b) bank b's PlanBankInfo, group_cost(g) group g's
  /// cost estimate. False, leaving the plan empty, when a count exceeds what carve() was sized for (the
  /// cluster checks its counts first, so a bound cluster never sees that) or when the strings that are to be
  /// units or split pass Sizes::string_units. Steps: the groups' places cleared; then, each a function
  /// below, every string's role (place_strings), the row units and their pieces (cut_units), the banks' roles
  /// and every range (cut_ranges), and every table's tasks and cost estimates (lay_tables). Plan time,
  /// O(strings + rows + banks + ranges + groups).
  template <class StringInfo, class BankInfo, class GroupCost>
  bool build(int strings, int rows, int banks, int groups, StringInfo&& string_info, BankInfo&& bank_info,
             GroupCost&& group_cost) noexcept {
    unbuild();
    if (strings < 0 || rows < 0 || banks < 0 || groups < 0 ||
        static_cast<std::size_t>(strings) > pieces_.size() ||
        static_cast<std::size_t>(rows) + static_cast<std::size_t>(strings) > units_.size() ||
        static_cast<std::size_t>(banks) > banks_.size() || static_cast<std::size_t>(groups) > groups_.size())
      return false;
    for (int g = 0; g < groups; ++g) groups_[static_cast<std::size_t>(g)] = PlanGroup{};
    n_groups_ = groups;
    bool built = place_strings(strings, rows, string_info);
    if (built) {
      cut_units(strings, rows, string_info);
      // Neither fails here: the asks keep every split within the range room, and most_units counts every
      // table's most.
      built = cut_ranges(strings, banks, string_info, bank_info) &&
              lay_tables(strings, banks, string_info, bank_info, group_cost);
    }
    if (!built) unbuild();
    return built;
  }

  /// LPT's preferred owners of table t's units for cap participants (the file comment), into
  /// order[0 .. table_units(t)) and starts[0 .. cap]: participant p's units are order[starts[p],
  /// starts[p + 1]), in ascending unit order. The units sorted by cost, longest first (ties: the lower
  /// unit); each in turn to the participant with the least load so far (ties: the lower participant).
  /// The spans are this plan's scratch (order(), starts()), which rt::JobPlan::set_preference copies.
  /// cap within 1 .. the bound. Plan time, or at a tick (Cluster::set_job_preference's caller):
  /// O(units log units + units cap), no allocation.
  void lpt(JobTable t, int cap) noexcept BDSM_NONBLOCKING {
    const auto n = static_cast<std::size_t>(table_units(t));
    lpt_units_ = static_cast<int>(n);
    const auto c = static_cast<std::size_t>(cap);
    // Table t's row of the estimates, by pointer: a plan with no unit room has an empty cost_, whose
    // element 0 does not exist (the asan build's UBSan reported &cost_[0] on BM_JunctionCluster's
    // shape: no host row, no string).
    const double* cost = cost_.data() + static_cast<std::size_t>(t) * max_units_;
    // 1. The units, longest first: a heap sort on the index array, by (cost desc, index asc).
    for (std::size_t i = 0; i < n; ++i) sorted_[i] = static_cast<std::uint32_t>(i);
    const auto before = [cost](std::uint32_t a, std::uint32_t b) noexcept BDSM_NONBLOCKING {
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

  /// The job protocol's spec of the built plan (of the cluster's own job, and the part of it in a job of
  /// several clusters: MultiClusterJob::prepare): one cluster (its driver `step` with `ctx`), a table per
  /// JobTable (phase scope: claimed per phase instance, ADR-0003 5.2's protocol note 1(f)) holding its
  /// built units (table_units), and a phase per JobPhase running fns[k] on table job_table(k), at most
  /// kJobPhasesPerSample of them opened per sample. The cluster's rows, for the protocol's record and its
  /// disjointness check: as many as the largest table's units, unit u of every table owning row u,
  /// so every table is a prefix of the one unit array. With a trailing unit in the capacity, one
  /// sub-block unit of the trailing kind behind the cluster's driver: `trail` per sample, `mix` at the
  /// end, both with ctx. The arrays are this plan's scratch; rt::JobPlan::init copies them. Plan time.
  ///
  /// `fns` is a span, not a reference to an array: Apple clang 17 (LLVM 19, macOS 15's Xcode) drops
  /// the nonblocking attribute from the elements of an array of rt::UnitFn reached through a
  /// reference or a decayed pointer, and -Wfunction-effects then rejects fns[k]'s conversion back to
  /// rt::UnitFn (an error under -Werror). A span keeps the elements' type; LLVM 20 and later accept both.
  [[nodiscard]] rt::JobSpec spec(rt::DriverStepFn step, void* ctx,
                                 std::span<const rt::UnitFn, kJobPhases> fns, rt::TrailFn trail,
                                 rt::SubBlockFn mix, int participants) noexcept {
    std::size_t rows = 0;
    for (int t = 0; t < kJobTables; ++t) {
      const auto n = static_cast<std::size_t>(table_units(static_cast<JobTable>(t)));
      if (n > rows) rows = n;
    }
    for (std::size_t u = 0; u < rows; ++u)
      unit_specs_[u] = rt::UnitSpec{static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u) + 1};
    for (int t = 0; t < kJobTables; ++t) {
      const std::span<const rt::UnitSpec> units(
          unit_specs_.data(), static_cast<std::size_t>(table_units(static_cast<JobTable>(t))));
      table_specs_[static_cast<std::size_t>(t)] = rt::TableSpec{rt::ClaimScope::phase, units};
    }
    for (int k = 0; k < kJobPhases; ++k) {
      const auto ku = static_cast<std::size_t>(k);
      const auto table = static_cast<std::uint32_t>(job_table(static_cast<JobPhase>(k)));
      phase_specs_[ku] = rt::PhaseSpec{table, fns[ku], ctx, rt::PhaseRole::claims};
    }
    cluster_spec_[0] = rt::ClusterSpec{
        step, ctx, static_cast<std::uint32_t>(rows), kJobPhasesPerSample, table_specs_, phase_specs_};
    for (rt::SubBlockSpec& t : trailing_spec_)
      t = rt::SubBlockSpec{rt::SubBlockKind::trailing, 0, nullptr, trail, ctx, mix};
    return rt::JobSpec{participants, cluster_spec_, trailing_spec_};
  }

  /// Whether any address among the first n of `parts()` (filled by the caller) repeats: one part used
  /// twice. Sorts them in place (a heap sort; deterministic), then compares neighbours. Plan time,
  /// O(n log n), no allocation.
  [[nodiscard]] bool repeats(std::size_t n) noexcept {
    if (n > parts_.size()) return false;
    heap_sort(parts_.data(), n,
              [](std::uintptr_t a, std::uintptr_t b) noexcept BDSM_NONBLOCKING { return a < b; });
    for (std::size_t i = 1; i < n; ++i)
      if (parts_[i] == parts_[i - 1]) return true;
    return false;
  }

  /// Where range i of `ranges` ranges over n items starts: floor(i n / ranges), so the ranges rise from
  /// 0 to n and differ in length by one at most (each holds at least one item when ranges <= n). In
  /// 64 bits: i n stays far inside it for any int counts.
  [[nodiscard]] static constexpr int split_at(int n, int ranges, int i) noexcept {
    return static_cast<int>(static_cast<std::int64_t>(i) * n / ranges);
  }
  /// The whole blocks of `block` slots that n slots take (the last one partly filled, where n is no
  /// multiple): what a split string's mode ranges are cut between.
  [[nodiscard]] static constexpr int blocks_of(int n, int block) noexcept { return (n + block - 1) / block; }

  // =========================================================================================================
  // Reading the plan (any time; indices not checked)
  // =========================================================================================================

  /// Host rows of the built plan (the cluster's H at its last successful prepare()).
  [[nodiscard]] int rows() const noexcept { return rows_; }
  /// The row units of the built plan: the rows, then the units on no row.
  [[nodiscard]] int units() const noexcept { return n_units_; }
  /// Those of them in the row form, which R1 runs whole (units(), where no row takes the strings form):
  /// the free table's first units.
  [[nodiscard]] int row_form_units() const noexcept { return row_form_; }
  /// The free table's whole-bank units, after row_form_units(): one per host bank that is not split, in
  /// bank order.
  [[nodiscard]] int bank_units() const noexcept { return bank_units_; }
  /// The bank of the free table's whole-bank unit row_form_units() + i.
  [[nodiscard]] int unit_bank(int i) const noexcept { return task(JobTable::free, row_form_ + i).index; }
  /// The split banks' mode ranges of the built plan (the modes table's units; the free table's after its
  /// whole-bank units), and their port ranges (the ports table's units), bank by bank.
  [[nodiscard]] int mode_ranges() const noexcept { return bank_modes_; }
  [[nodiscard]] int port_ranges() const noexcept { return bank_ports_; }
  /// The split banks' mode range r, and port range r (part: the bank).
  [[nodiscard]] const PlanRange& mode_range(int r) const noexcept {
    return mode_ranges_[static_cast<std::size_t>(r)];
  }
  [[nodiscard]] const PlanRange& port_range(int r) const noexcept {
    return port_ranges_[static_cast<std::size_t>(r)];
  }
  /// The strings of the built plan that are units of their own (StringRole::unit).
  [[nodiscard]] int string_units() const noexcept { return string_units_; }
  /// The split strings' mode ranges of the built plan, and their port ranges, string by string.
  [[nodiscard]] int string_mode_ranges() const noexcept { return n_mode_ranges_ - bank_modes_; }
  [[nodiscard]] int string_port_ranges() const noexcept { return n_port_ranges_ - bank_ports_; }
  /// The split strings' mode range r, and port range r (part: the string).
  [[nodiscard]] const PlanRange& string_mode_range(int r) const noexcept {
    return mode_range(bank_modes_ + r);
  }
  [[nodiscard]] const PlanRange& string_port_range(int r) const noexcept {
    return port_range(bank_ports_ + r);
  }
  /// The sub-stepped groups of the built plan (the groups table's units), and group g's place.
  [[nodiscard]] int groups() const noexcept { return n_groups_; }
  [[nodiscard]] const PlanGroup& group(int g) const noexcept { return groups_[static_cast<std::size_t>(g)]; }
  /// The trailing output units of the plan: Capacity::trailing_units (0 with no job path).
  [[nodiscard]] int trailing_units() const noexcept { return static_cast<int>(trailing_spec_.size()); }
  /// Group g's place, to write: the driver's mark between phases, its commit unit's books in G6.
  [[nodiscard]] PlanGroup& group(int g) noexcept BDSM_NONBLOCKING {
    return groups_[static_cast<std::size_t>(g)];
  }
  /// Bank b's place: the split asked for and the built plan's role (banks past the cluster's banks:
  /// the defaults, not split, on the driver). b below the capacity's banks.
  [[nodiscard]] const PlanBank& bank(int b) const noexcept { return banks_[static_cast<std::size_t>(b)]; }
  /// Banks with a place: the capacity's banks (0 for a cluster with no job path).
  [[nodiscard]] int bank_places() const noexcept { return static_cast<int>(banks_.size()); }
  /// String s's place: what was asked for it and the built plan's role. s below the capacity's strings.
  [[nodiscard]] const PlanStringPlace& string(int s) const noexcept {
    return strings_[static_cast<std::size_t>(s)];
  }
  /// Table t's units (lay_tables).
  [[nodiscard]] int table_units(JobTable t) const noexcept { return n_tasks_[static_cast<std::size_t>(t)]; }
  /// What unit u of table t works on (0 <= u < table_units(t)).
  [[nodiscard]] const PlanTask& task(JobTable t, int u) const noexcept {
    return tasks_[static_cast<std::size_t>(t) * max_units_ + static_cast<std::size_t>(u)];
  }
  /// Pieces of the built plan, over every unit.
  [[nodiscard]] int pieces() const noexcept { return n_pieces_; }
  /// Row unit u.
  [[nodiscard]] const PlanUnit& unit(int u) const noexcept { return units_[static_cast<std::size_t>(u)]; }
  /// Row unit u's pieces, in string order.
  [[nodiscard]] std::span<const PlanPiece> pieces(int u) const noexcept {
    const PlanUnit& x = unit(u);
    return {pieces_.data() + x.first_piece, static_cast<std::size_t>(x.pieces)};
  }
  /// Unit u's cost estimate in table t (relative: it only orders the units; 0 <= u < table_units(t)).
  [[nodiscard]] double cost(JobTable t, int u) const noexcept {
    return cost_[static_cast<std::size_t>(t) * max_units_ + static_cast<std::size_t>(u)];
  }
  /// The last lpt()'s map: its order (its table's table_units() entries) and its shares (cap + 1).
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
  bool push_input(const JobInput& in) noexcept BDSM_NONBLOCKING {
    if (log_used_ >= log_.size()) return false;
    log_[log_used_++] = in;
    return true;
  }
  /// Drop every staged input (a job has consumed them, or the caller withdraws them). O(1).
  void clear_inputs() noexcept BDSM_NONBLOCKING { log_used_ = 0; }

 private:
  // -- The build's steps (build()) --------------------------------------------------------------------------

  /// The built plan emptied: no unit, range, group or task (the places and what was asked stay).
  void unbuild() noexcept {
    rows_ = n_units_ = n_pieces_ = 0;
    row_form_ = bank_units_ = string_units_ = 0;
    n_mode_ranges_ = n_port_ranges_ = bank_modes_ = bank_ports_ = 0;
    n_groups_ = 0;
    lpt_units_ = 0;
    for (int& n : n_tasks_) n = 0;
  }

  /// Puts the split `modes` x `ports` in a part's place (its `mode_ranges` and `port_ranges`), if the
  /// splits asked of every bank and string then fit the range room; else false, changing nothing.
  bool ask_split(int& mode_ranges, int& port_ranges, int modes, int ports) noexcept {
    const int was_modes = mode_ranges;
    const int was_ports = port_ranges;
    mode_ranges = modes;
    port_ranges = ports;
    std::size_t m = 0;
    std::size_t q = 0;
    const auto count = [&m, &q](const auto& place) noexcept {
      if (!split_asked(place)) return;  // not split: no range unit
      m += static_cast<std::size_t>(place.mode_ranges);
      q += static_cast<std::size_t>(place.port_ranges);
    };
    for (const PlanBank& b : banks_) count(b);
    for (const PlanStringPlace& s : strings_) count(s);
    if (m <= mode_ranges_.size() && q <= port_ranges_.size()) return true;
    mode_ranges = was_modes;
    port_ranges = was_ports;
    return false;
  }
  /// Whether a part's place asks for a split.
  template <class Place>
  static bool split_asked(const Place& p) noexcept {
    return p.mode_ranges != 1 || p.port_ranges != 1;
  }
  /// Whether string s was asked to be a unit of its own or split.
  [[nodiscard]] bool asked_apart(std::size_t s) const noexcept {
    return strings_[s].unit || split_asked(strings_[s]);
  }

  /// Every string's role, and which host rows take the strings form (their units, made here empty). False
  /// when the strings that are to be units or split pass the room for them.
  template <class StringInfo>
  bool place_strings(int strings, int rows, StringInfo& string_info) noexcept {
    // 1. A row takes the strings form when any of its host-rate strings was asked to be a unit or split:
    //    its chains then need folds, so every string on it is a unit.
    for (int h = 0; h < rows; ++h) units_[static_cast<std::size_t>(h)] = PlanUnit{h, 0, 0, false};
    for (int s = 0; s < strings; ++s) {
      const PlanString d = string_info(s);
      if (d.row >= 0 && !d.substep && asked_apart(static_cast<std::size_t>(s)))
        units_[static_cast<std::size_t>(d.row)].strings = true;
    }
    // 2. Each string's role. A split asked of a string that may not be (PlanString::splits), or of one with
    //    nothing to cut, leaves it whole: a unit on its row; on no row, its own row unit, as asking it to be
    //    a unit does.
    std::size_t apart = 0;
    for (int s = 0; s < strings; ++s) {
      const PlanString d = string_info(s);
      PlanStringPlace& place = strings_[static_cast<std::size_t>(s)];
      if (d.substep)
        place.role = StringRole::substep;
      else if (split_asked(place) && d.splits && d.slots > 0 && d.ports > 0)
        place.role = StringRole::split;
      else if (d.row >= 0 && units_[static_cast<std::size_t>(d.row)].strings)
        place.role = StringRole::unit;
      else
        place.role = StringRole::row;
      if (place.role == StringRole::unit) ++string_units_;
      if (place.role == StringRole::unit || place.role == StringRole::split) ++apart;
    }
    return apart <= string_room_;
  }

  /// The row units and their pieces, from the roles. Rows take units 0 .. rows - 1; each row's pieces are
  /// its strings in string order, a string extending its row's last piece when it is the next string of the
  /// same run as the one before it in string order (that string is then the row's last) and neither stands
  /// apart (a unit, split, or on no row and asked to be either); the strings on no row follow, a unit per
  /// piece, cut by the same rule, a split string's in the strings form.
  template <class StringInfo>
  void cut_units(int strings, int rows, StringInfo& string_info) noexcept {
    const auto apart = [this](int s, const PlanString& d) noexcept {
      const auto i = static_cast<std::size_t>(s);
      return strings_[i].role == StringRole::unit || strings_[i].role == StringRole::split ||
             (d.row < 0 && asked_apart(i));
    };
    // 1. Count each row's pieces (into its unit's pieces), and the pieces on no row.
    int rowless = 0;
    PlanString prev{};
    bool prev_apart = false;
    for (int s = 0; s < strings; ++s) {
      const PlanString d = string_info(s);
      const bool own = apart(s, d);
      if (s == 0 || own || prev_apart || !extends_piece(prev, d)) {
        if (d.row >= 0)
          ++units_[static_cast<std::size_t>(d.row)].pieces;
        else
          ++rowless;
      }
      prev = d;
      prev_apart = own;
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
    // 3. Place every string: in its row's last piece or a new one at the row's end; a string on no row
    //    in the last rowless piece or a new unit. The same rule as step 1, so the counts agree.
    int next_rowless = first;  // the next rowless piece's index
    prev = PlanString{};
    prev_apart = false;
    for (int s = 0; s < strings; ++s) {
      const PlanString d = string_info(s);
      const bool own = apart(s, d);
      const bool extends = s > 0 && !own && !prev_apart && extends_piece(prev, d);
      if (d.row >= 0) {
        PlanUnit& unit = units_[static_cast<std::size_t>(d.row)];
        if (extends) {
          ++pieces_[static_cast<std::size_t>(unit.first_piece + unit.pieces - 1)].count;
        } else {
          pieces_[static_cast<std::size_t>(unit.first_piece + unit.pieces)] = piece_of(s, d);
          ++unit.pieces;
        }
      } else if (extends) {
        ++pieces_[static_cast<std::size_t>(next_rowless - 1)].count;
      } else {
        const bool split = strings_[static_cast<std::size_t>(s)].role == StringRole::split;
        units_[static_cast<std::size_t>(rows + (next_rowless - first))] =
            PlanUnit{-1, next_rowless, 1, split};
        pieces_[static_cast<std::size_t>(next_rowless)] = piece_of(s, d);
        ++next_rowless;
      }
      prev = d;
      prev_apart = own;
    }
  }

  /// The banks' roles, and every range: in bank order, a bank that hosts no string runs on the driver; a
  /// host bank that is not split, or cannot be (not on the generic path, or no mode), is whole; a host bank
  /// on the generic path with a split asked for is split into min(asked, modes) mode ranges and min(asked,
  /// ports) port ranges, cut evenly at split_at's points; then, in string order, each split string into
  /// min(asked, blocks) mode ranges of whole blocks (the last ending at its slots) and min(asked, ports)
  /// port ranges. False when the ranges pass the room carved for them.
  template <class StringInfo, class BankInfo>
  bool cut_ranges(int strings, int banks, StringInfo& string_info, BankInfo& bank_info) noexcept {
    for (int b = 0; b < banks; ++b) {
      PlanBank& place = banks_[static_cast<std::size_t>(b)];
      const PlanBankInfo d = bank_info(b);
      if (!d.host) {
        place.role = BankRole::driver;
      } else if (!split_asked(place) || !d.generic || d.modes < 1 || d.ports < 1) {
        place.role = BankRole::whole;
      } else {
        place.role = BankRole::split;
        if (!cut(b, d.modes, 1, d.ports, place.mode_ranges, place.port_ranges)) return false;
      }
    }
    bank_modes_ = n_mode_ranges_;
    bank_ports_ = n_port_ranges_;
    for (int s = 0; s < strings; ++s) {
      const PlanStringPlace& place = strings_[static_cast<std::size_t>(s)];
      if (place.role != StringRole::split) continue;
      const PlanString d = string_info(s);
      if (!cut(s, d.slots, d.block, d.ports, place.mode_ranges, place.port_ranges)) return false;
    }
    return true;
  }
  /// Part `part`'s ranges, appended to both lists: `slots` slots in at most `modes` mode ranges whose cuts
  /// fall on multiples of `block`, `ports` ports in at most `port_ranges` port ranges, each clamped so that
  /// every range holds a block or a port. False when a list is full.
  bool cut(int part, int slots, int block, int ports, int modes, int port_ranges) noexcept {
    const int blocks = blocks_of(slots, block);
    const int m = modes < blocks ? modes : blocks;
    const int q = port_ranges < ports ? port_ranges : ports;
    if (static_cast<std::size_t>(n_mode_ranges_) + static_cast<std::size_t>(m) > mode_ranges_.size() ||
        static_cast<std::size_t>(n_port_ranges_) + static_cast<std::size_t>(q) > port_ranges_.size())
      return false;
    for (int i = 0; i < m; ++i) {
      const int end = split_at(blocks, m, i + 1) * block;
      mode_ranges_[static_cast<std::size_t>(n_mode_ranges_++)] =
          PlanRange{part, split_at(blocks, m, i) * block, end < slots ? end : slots};
    }
    for (int j = 0; j < q; ++j)
      port_ranges_[static_cast<std::size_t>(n_port_ranges_++)] =
          PlanRange{part, split_at(ports, q, j), split_at(ports, q, j + 1)};
    return true;
  }

  /// Every table's units, kind after kind in the order JobTable lists them, each with its cost estimate:
  /// relative within its table (in modes' worth, but in R5's, whose unit is an advance). False when a table
  /// would pass its room.
  template <class StringInfo, class BankInfo, class GroupCost>
  bool lay_tables(int strings, int banks, StringInfo& string_info, BankInfo& bank_info,
                  GroupCost& group_cost) noexcept {
    bool ok = true;
    const auto add = [this, &ok](JobTable t, TaskKind kind, int index, double cost) noexcept {
      ok = add_task(t, PlanTask{kind, index}, cost) && ok;
    };
    // 1. The row units: whole in R1 and R3 in the row form; in the strings form its two folds, R1c's and
    //    R3's; in either form its boundaries' advance in R5.
    for (int u = 0; u < n_units_; ++u) {
      const PlanUnit& x = unit(u);
      double pass = 0.0;   // the row form's R1 and R3: its strings' passes
      double fold = 0.0;   // the strings form's R3: its strings' reactions
      double terms = 0.0;  // the strings form's R1c: the chain, and its split strings' hybrid terms
      double count = 0.0;  // R5: an advance per string
      for (const PlanPiece& pc : pieces(u))
        for (int s = pc.first; s < pc.first + pc.count; ++s) {
          const PlanString d = string_info(s);
          const bool split = strings_[static_cast<std::size_t>(s)].role == StringRole::split;
          pass += pass_cost(d);
          fold += d.substep ? kSubstepCost : kStringCost;
          terms += split ? kStringCost : 1.0;
          count += kAdvanceCost;
        }
      if (x.strings)
        add(JobTable::folds, TaskKind::row, u, terms);
      else
        add(JobTable::free, TaskKind::row, u, pass);
      add(JobTable::apply, TaskKind::row, u, x.strings ? fold : pass);
      add(JobTable::advance, TaskKind::row, u, count);
    }
    row_form_ = table_units(JobTable::free);
    // 2. The banks: a whole one's free pass, its multiply-adds; a split one's ranges, in R1, R1b, B4a, B4b.
    for (int b = 0; b < banks; ++b) {
      if (banks_[static_cast<std::size_t>(b)].role != BankRole::whole) continue;
      const PlanBankInfo d = bank_info(b);
      add(JobTable::free, TaskKind::bank, b, static_cast<double>(d.modes) * static_cast<double>(d.ports + 1));
      ++bank_units_;
    }
    for (int r = 0; r < bank_modes_; ++r) {
      add(JobTable::free, TaskKind::bank_range, r, length(mode_range(r)));
      add(JobTable::modes, TaskKind::bank_range, r, length(mode_range(r)));
    }
    for (int r = 0; r < bank_ports_; ++r) {
      const double sums = length(port_range(r)) * static_cast<double>(bank_info(port_range(r).part).modes);
      add(JobTable::free_ports, TaskKind::bank_range, r, sums);
      add(JobTable::ports, TaskKind::bank_range, r, sums);
    }
    // 3. The strings that are units, in R1 and R4s, and the split ones' ranges, in R1, R1b, R4s and R5.
    for (int s = 0; s < strings; ++s) {
      if (strings_[static_cast<std::size_t>(s)].role != StringRole::unit) continue;
      add(JobTable::free, TaskKind::string, s, pass_cost(string_info(s)));
      add(JobTable::strings, TaskKind::string, s, pass_cost(string_info(s)));
    }
    for (int r = 0; r < string_mode_ranges(); ++r) {
      add(JobTable::free, TaskKind::string_range, r, length(string_mode_range(r)));
      add(JobTable::strings, TaskKind::string_range, r, length(string_mode_range(r)));
    }
    for (int r = 0; r < string_port_ranges(); ++r) {
      const PlanRange& x = string_port_range(r);
      const double sums = length(x) * static_cast<double>(string_info(x.part).slots);
      add(JobTable::free_ports, TaskKind::string_range, r, sums);
      add(JobTable::advance, TaskKind::string_range, r, sums * kAdvanceCost / kAdvanceModes);
    }
    // 4. The sub-stepped groups, one unit each in their three phases.
    for (int g = 0; g < n_groups_; ++g) add(JobTable::groups, TaskKind::group, g, group_cost(g));
    return ok;
  }
  /// Appends one unit to table t; false when it has as many as a table may hold.
  bool add_task(JobTable t, PlanTask task, double cost) noexcept {
    const auto ti = static_cast<std::size_t>(t);
    const auto n = static_cast<std::size_t>(n_tasks_[ti]);
    if (n >= max_units_) return false;
    tasks_[ti * max_units_ + n] = task;
    cost_[ti * max_units_ + n] = cost;
    ++n_tasks_[ti];
    return true;
  }

  // -- Its pieces and costs ---------------------------------------------------------------------------------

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
  /// A string's relative cost in a pass over its modes (R1's, R3's in the row form, R4s's): its modes plus
  /// kStringCost (its hybrid terms, its reaction and its chain), a sub-stepped string's kSubstepCost (its
  /// record's terms only: its group moves its modes). Relative: only the order counts.
  static double pass_cost(const PlanString& d) noexcept {
    return d.substep ? kSubstepCost : static_cast<double>(d.modes) + kStringCost;
  }
  /// A range's modes or ports.
  static double length(const PlanRange& r) noexcept { return static_cast<double>(r.end - r.begin); }
  static constexpr double kStringCost = 16.0;  ///< a string's fixed work per pass, in modes' worth
  static constexpr double kSubstepCost = 4.0;  ///< a sub-stepped string's per pass here, in modes' worth
  /// R5's table: a boundary's advance is the unit of its costs, as much as a port's sum over
  /// kAdvanceModes modes.
  static constexpr double kAdvanceCost = 1.0;
  static constexpr double kAdvanceModes = 16.0;

  /// An in-place heap sort of a[0 .. n) by `before` (a strict weak order; a total order makes it
  /// deterministic), with no allocation.
  template <class U, class Before>
  static void heap_sort(U* a, std::size_t n, Before before) noexcept BDSM_NONBLOCKING {
    // Sift a[i] down in the heap a[0 .. m), whose root holds the element that sorts last.
    const auto sift = [&](std::size_t i, std::size_t m) noexcept BDSM_NONBLOCKING {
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
  std::span<PlanUnit> units_;           ///< the row units: rows 0 .. rows_ - 1, then the units on no row
  std::span<PlanPiece> pieces_;         ///< every row unit's pieces, unit by unit
  std::span<PlanBank> banks_;           ///< a place per bank: the split asked for, the built role
  std::span<PlanStringPlace> strings_;  ///< a place per string: what was asked, the built role
  std::span<PlanRange> mode_ranges_;    ///< the split banks' mode ranges, bank by bank, then the strings'
  std::span<PlanRange> port_ranges_;    ///< the split banks' port ranges, bank by bank, then the strings'
  std::span<PlanGroup> groups_;         ///< a place per sub-stepped group, in group order
  std::span<PlanTask> tasks_;           ///< per table t, per unit u: [t max_units_ + u]
  std::span<double> cost_;              ///< the same units' cost estimates
  std::span<std::uint32_t> sorted_;     ///< lpt(): the units by cost
  std::span<std::uint32_t> order_;      ///< lpt(): a map's order
  std::span<std::uint8_t> owner_;       ///< lpt(): each unit's participant (< rt::JobPlan::kMaxParticipants)
  std::span<double> load_;              ///< lpt(): each participant's load so far
  std::span<std::uint32_t> starts_;     ///< lpt(): a map's shares, cap + 1 entries
  std::span<std::uint32_t> cursor_;     ///< lpt(): each share's next place in order_
  std::span<std::uintptr_t> parts_;     ///< repeats(): the parts' addresses, sorted
  std::span<rt::UnitSpec> unit_specs_;  ///< spec(): unit u of every table owns row u
  std::span<rt::TableSpec> table_specs_;       ///< spec(): a table per JobTable
  std::span<rt::PhaseSpec> phase_specs_;       ///< spec(): a phase per JobPhase
  std::span<rt::ClusterSpec> cluster_spec_;    ///< spec(): the one cluster
  std::span<rt::SubBlockSpec> trailing_spec_;  ///< spec()'s trailing output unit (none, or one)
  std::span<PlanGranule> job_block_;           ///< rt::JobPlan's records and words, built at every prepare()
  std::span<PlanGranule> scratch_block_;       ///< the participants' scratch, scratch_stride_ bytes each
  std::span<JobInput> log_;                    ///< the input log
  // -- Sizes and the built plan's counts --------------------------------------------------------------------
  std::size_t max_units_ = 0;        ///< units carved per table (max_table_units): tasks_' and cost_'s stride
  std::size_t string_room_ = 0;      ///< strings that may be units or split (Sizes::string_units)
  std::size_t participants_ = 0;     ///< participants with scratch (the bound, once carved)
  std::size_t scratch_doubles_ = 0;  ///< doubles per participant
  std::size_t scratch_stride_ = 0;   ///< bytes per participant's scratch: whole granules
  int rows_ = 0;                     ///< host rows
  int n_units_ = 0;                  ///< row units
  int n_pieces_ = 0;                 ///< pieces
  int row_form_ = 0;                 ///< the free table's row units: those in the row form
  int bank_units_ = 0;               ///< the free table's whole-bank units
  int string_units_ = 0;             ///< strings that are units of their own
  int n_mode_ranges_ = 0;            ///< mode ranges, the split banks' and then the split strings'
  int n_port_ranges_ = 0;            ///< port ranges, likewise
  int bank_modes_ = 0;               ///< the split banks' mode ranges
  int bank_ports_ = 0;               ///< the split banks' port ranges
  int n_groups_ = 0;                 ///< the sub-stepped groups
  int n_tasks_[kJobTables] = {};     ///< each table's units
  int lpt_units_ = 0;                ///< lpt(): its table's units, order()'s length
  std::size_t log_used_ = 0;         ///< the input log's staged entries (inputs())
};

}  // namespace bdsm
