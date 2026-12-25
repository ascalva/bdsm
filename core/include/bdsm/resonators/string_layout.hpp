#pragma once
// -- Resonators / StringLayout: many strings' modes in one store, stepped in one pass per phase -------------
// OBJECT:    one arena store for the modes of many Craig-Bampton strings: each string a segment of
//            slots, its modes padded with inert slots to its kernels' chunk, the columns the fused
//            kernels read stored in blocks of one chunk each; each string's ModalBank and CBString
//            are views of their segment; the run kernels, free_run and apply_run, which take
//            consecutive segments of one port count through a phase with no call to their banks;
//            and the range form of one segment's step (the segment_ units), for a string whose step
//            several participants share.
// INVARIANT: a layout string steps as an arena string does, through its own bank or through the runs:
//            the same values bit for bit, its audit included, but for the sign of a zero sum (an end
//            flow, or a free flow with a known effort, may be +0 where the bank's is -0); a segment's
//            step made of the range form's units, in a layout of any capacity (rows as wide as the
//            segment's ports, or wider), in any partition of its slots into ranges on whole blocks
//            and of its ports (empty ranges included; the bounds: "The range form") and in any order
//            within each phase, leaves every value its run kernels leave, bit for bit, signed zeros
//            included (a NaN as a NaN); the padding stays inert (every coefficient, weight and state
//            +0, the negated coefficients -0), since no non-finite effort reaches it (the run kernels
//            and the units test the efforts in T: a double beyond T's range is not finite there); each
//            segment's first block starts on a 64-byte boundary; init carves exactly required_bytes();
//            the run kernels and the units never allocate, lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_string_layout.cpp's "the run kernels are bit-identical to the per-bank path
//            on a mixed scene" and "random scenes: the run kernels and the per-bank path agree bit
//            for bit" (audits included), "under flush-to-zero the run path matches the per-bank path
//            up to the sign of zero", "with IEEE subnormals a padded run turns an end flow of -0 from
//            underflowed products +0", "a segment's padding turns its flushed end flows +0, under
//            flush-to-zero", "a non-finite effort leaves no trace in a layout string's padding: after
//            a reset the run path matches", "layout segments are aligned and padded, and the layout
//            keeps to its capacity", "layout capacity, refused inits and refused strings", "a string
//            whose bank left its layout runs on the per-bank path", "an asleep segment is skipped and
//            wakes on an effort, as a sleeping bank does", "a layout string's own bank steps as an
//            arena bank's at every tail length, zero signs included" and "the build's floating-point
//            rules: no implicit contraction, fmadd fused where FMA is fast"; test_dampers_layout.cpp
//            (damped strings' runs and their dashpot terms against the per-bank path);
//            test_string_ranges.cpp's "a string's step in units gives the whole step's bits in every
//            partition of a short string", "... in random partitions of long strings" and "a split
//            segment's port-range units must sum its padding: constructed lanes of -0 show the inert
//            slots' +0" (the units against the run kernels, every slot of the padding compared after
//            every pass: partitions with empty ranges, a segment with no padding, a layout whose rows
//            are wider than the segment's ports, and efforts finite as doubles and infinite in T in
//            steps that are not audited included; and its mutants), with test_mode_ranges.cpp's
//            sums of -0 on every sum path of the kernels the units call (the next free sums'
//            included);
//            test_realtime.cpp's "T5 no allocation in the StringLayout run kernels"; static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it,
//            and the static_asserts on the run kernels' port counts; at run time CI's rtsan job
//            (RealtimeSanitizer), which runs these tests.
// SEE:       ADR-0003 6.3 (blocks, padding, the negated columns, the strided per-string accessors);
//            DESIGN.md's rule "Struct-of-arrays layout, double, contiguous mode coefficients";
//            docs/PROGRESS.md, open question 10 (why a layout); modal_bank.hpp (the bank a segment
//            holds); cb_string.hpp (the string, its hybrid terms); mode_kernels.hpp (the loops,
//            "Padding", "Signs", "The range form"); mode_column.hpp (the strided columns);
//            cluster.hpp (build_runs, run_free, run_apply: who forms the runs and calls them);
//            ADR-0003 5.2 and 15.3 item 4 (units the plan defines, mode ranges within one string; a
//            sum split by ranges stays whole on one participant); docs/PROGRESS.md, open question 29
//            (the plan of the parallel step's build, P3, and its question 4(e): the range form of the
//            one- to four-port strings).
//
// Why a layout. At piano scale, with every string a bank of its own, the strings cost 172% of a core
// against a 70% budget, and the per-bank overhead dominated (docs/PROGRESS.md, open question 10;
// decided: lay all strings' modes out contiguously, and run segmented passes over them). A
// StringLayout holds the modes of many Craig-Bampton strings (cb_string.hpp) in one struct-of-arrays
// store, and a Cluster advances a run of consecutive strings with one pass per phase instead of one
// bank call per string.
//
// Segments and padding. Each string is a segment of slots [offset, offset + slots): its modes, then
// inert slots (every coefficient, weight and state +0; the negated coefficients -0) up to a whole
// number of its kernels' chunks, block_modes(P) slots: 8 for one or two ports, 4 for three or four
// (ADR-0003 6.3). So the runs' kernels take every segment in whole chunks, with no scalar tail, and
// their sums are those of the segment so padded (mode_kernels.hpp, "Padding").
//
// Blocks. The columns the fused kernels read are stored in blocks, one per chunk of a segment
// (ADR-0003 6.3's first row, as amended on 2026-12-13: a string's kernel chunks as one memory
// stream). With L = block_modes(P), a block holds block_stride(P) = L (5 + P) elements, in the
// Column order:
//
//   q[L] v[L] ndk[L] ncq[L] y0[L] w_0[L] ... w_{P-1}[L]        ndk = -delta, ncq = -c_q (negated:
//                                                              mode_kernels.hpp, "Signs")
//
// A segment's blocks are consecutive, the first on a 64-byte boundary (Arena::kAlign): every column
// chunk is then aligned to its size, and no vector of a chunk crosses a cache line. A block is a
// kernel chunk so that a bank's scalar tail (its last modes, fewer than L) lies in one block and runs
// the contiguous tail's loop (mode_kernels.hpp, "Addressing"). dv, mass, stiff and diss, which the
// fused step does not read, are contiguous columns at the segment's slots. The whole store:
//
//   array                                   per segment g                  at
//   blocks: q v ndk ncq y0 w_0 .. w_{P-1}   its chunks, block by block     from hot_off_[g]
//   dv, mass, stiff, diss                   its modes, then its padding    slots offset_[g] to offset_[g+1]
//   flow_now flow_free flow_end ext eff     its bank's port rows, and the  row g, stride ports()
//     quiet, next_free                      precomputed free sums
//   Y0                                      its bank's admittance          a block of ports()^2
//   psi, G, ftilde                          its CBString's interior rows   row g, stride iw_
//   CBBoundary, CBDashpot, fresh, h, bank   its records                    entry g
//
// ports() is the capacity's port count, the widest a segment may have (a segment's bank uses the
// first P of its row and the first P^2 of its Y0 block), and iw_ = max(ports() - 1, 1).
//
// Views, not copies. A string carved here (CBString::init(StringLayout&, ...)) is a view of its
// segment: its ModalBank addresses its modes through ModeColumns with the segment's block stride
// (mode_column.hpp: ADR-0003 6.3's strided per-string accessors) and runs its kernels with Blocked
// addressing (mode_kernels.hpp), and its CBString's boundary and dashpot records and interior rows
// are the layout's. So the bank and its CBString work exactly as an arena string's, and every
// per-bank function, the per-bank Cluster path included, still applies to them.
//
// The run kernels. free_run and apply_run advance `count` consecutive segments that all have P
// ports, one after another, with no call to the strings' banks: per segment the port rows, the mode
// kernels over the padded slots (mode_kernels.hpp, the kernels ModalBank runs), and in free_run the
// string's free hybrid terms (CBString::hybrid_terms: the boundary's start velocity v_b_now; R0 [N],
// the force on the string's end before the solve's delta and efforts; and ftilde, the interior ports'
// free end flows with the constraint mode's share). With one to three ports (kFused) apply_run makes
// one fused pass that also precomputes the next free pass, so that each sample passes over those
// modes once. Cluster::prepare() groups consecutive layout strings of one port count into runs
// (Cluster::build_runs), and the Cluster's step calls these for every run (run_free, run_apply):
//
//   Cluster step   function                per segment of the run
//   1 free         free_run<P, Full>       flow_now = flow_end; the known efforts; the free sums,
//                                          precomputed or by the free kernel; the hybrid terms and an
//                                          engaged dashpot's; done(i, its boundary record)
//   2-5 solve      (the Cluster)           the efforts, and each string's boundary velocity change
//   6 apply        apply_run<P, Audit>     delta_of(i); the efforts, beta's from delta; the update:
//                                          fused, two-pass (four ports) or audited
//
// The precomputed free pass and the marks. Each segment has a byte of two marks (ModalBank::
// Storage::fresh), which the bank clears on any change through its own functions, its steps included.
// kNextFree: the fused apply stores the next step's free sums (next_free) and sets it; free_run takes the
// sums, doing no mode work, when it is still set, the step has no known effort, and it is not audited
// (Full: the audited apply reads the dv the free kernel writes); every other apply_run, and an asleep step,
// leave it clear, so the sums are taken only while they still hold. kUntouched: every apply_run sets it,
// and a change of the string's motion between two steps clears it, one outside its modes too (its boundary's
// state or constants, its constraint mode, its dashpot's port: ModalBank::note_change). So a caller learns
// with one pass over a run's bytes whether every string of it moves on as the last step left it (untouched):
// what a Cluster's live set asks before each sample (cluster_live.hpp). CBString::advance_boundary clears
// nothing: it is the last part of the step itself.
//
// Bit-identity with the per-bank path. Per mode the arithmetic is the same function: both paths run
// the kernels of mode_kernels.hpp, and where the fused step recomputes the free increment from q
// and v, it evaluates the expression the free kernel evaluated and stored. Per port, the flow sums
// use the same lanes in the same order: a segment starts at lane 0 as a bank does, a bank's scalar
// tail puts mode chunk_end + l on lane l as the padded chunk does, and each inert slot adds an
// exact zero to its lane, which leaves every lane as it is but can turn a lane of -0 into +0 ("Zero
// signs" below). The hybrid terms, the beta effort, the dashpot's terms and the audit use the same
// functions as the per-bank path (CBString::hybrid_terms, beta_effort, dashpot_free;
// ModalBank::step_audit), and an audited apply is the one out-of-line kernels::apply_modes_audited
// both paths call. Equal expressions round equally wherever they are inlined, because the source,
// not the compiler, decides every rounding (bdsm/fp.hpp): implicit contraction is off on every
// compiler (bdsm_fp_rules), and each multiply-add that fuses is an explicit bdsm::fmadd, fused where
// the target has fast FMA and unfused elsewhere, in every caller alike (a contracted llvm.fmuladd
// was not: the loop vectorizer could split it in one caller and not in another). So a cluster
// stepped through its runs is bit-identical to one stepped string by string, its audit included,
// but for the sign of a zero sum; no summation order changes, and test_string_layout.cpp checks it
// bitwise on every build, and checks the rules.
//
// Zero signs. A lane starts at +0 and becomes -0 only when a multiply-add's result is negative but
// too small for T: with IEEE subnormals, at most half the smallest subnormal, it rounds to -0, which
// only a fused multiply-add can give (unfused, the product rounds first and a sum that small is
// exact, so a zero sum is +0); under flush-to-zero (DenormalGuard, with which bdsmcore renders) it is
// flushed to -0 below the smallest normal. Where an inert slot then adds its +0 product (to the end
// flows, and to the free sums of a step with a known effort: mode_kernels.hpp, "Padding") such a
// lane turns +0, while the bank's scalar tail leaves it -0. So where the per-bank path's sum is -0
// the run path's can be +0, with IEEE subnormals or under flush-to-zero, and the two paths agree up
// to the sign of zero; the free sums without a known effort, the precomputed ones included, get -0
// products from the padding and agree bit for bit. A zero's sign changes no nonzero value in these
// kernels (they add and multiply), so their values agree. test_string_layout.cpp compares whole
// clusters bitwise with flush-to-zero off (on scenes where no padded lane is -0) and up to the sign
// of zero with it on, and pins an end flow of -0 per bank that the run path's padding makes +0, with
// IEEE subnormals. A mode the bank runs in its scalar tail runs in a padded vector chunk here; the
// free increment's sign is the source's in both (mode_kernels.hpp, "Signs"), from any state, one
// with negative zeros included (set_state can write them; before the negated columns, an exactly
// zero increment from zeros of opposite signs was -0 in the padded chunk and +0 in the bank's folded
// tail).
//
// Non-finite efforts. In an inert slot 0 * inf and 0 * NaN are NaN: a kernel that applied a
// non-finite effort over the padded segment would leave NaN in the padding, which no reset of the
// string's bank reaches (clear, set_state and go_to_sleep set its own modes), and every later pass
// would add it to the lane sums, so the string's flows would stay NaN after the reset. A step whose
// efforts are not all finite in T (a double effort beyond float's range included) therefore runs
// the kernel on the segment's own modes with the scalar tail, the bank's form, out of line. The
// padding never meets such an effort: through the non-finite steps the flows are the per-bank path's
// (bit for bit, or NaN where it has NaN), and after a reset of the bank they are bit-identical again.
//
// The range form: one segment's step in units. The parallel step may share one string's step among
// participants (ADR-0003 15.3 item 4; its plan's question 4(e), decided on 2026-12-18:
// docs/PROGRESS.md, open question 29). Each pass is split into mode-range units, the per-mode work
// over a range of the padded segment's slots, and port-range units, some ports' flow sums over every
// slot, run in two phases with a completion count between them (mode_kernels.hpp, "The range form":
// why a sum cannot be cut, and why each unit gives the whole kernel's bits). What a pass does once
// per string is one unit's: the free pass's hybrid terms, after its port ranges, and the apply's
// efforts row, before its mode ranges. Per step, phase by phase (the units of a phase in any order,
// on any participants; a count between two phases):
//
//   pass    unit                                 writes
//   free    segment_free_modes(seg, m0, m1, xr)  dv over [m0, m1), or nothing (the precomputed sums)
//           segment_free_ports(seg, a0, a1, xr)  flow_now, ext and flow_free of the ports [a0, a1)
//           segment_free_terms(seg, dash_port)   v_b_now, R0 and ftilde (an engaged dashpot's terms)
//   apply   segment_apply_efforts(seg, er, d)    the efforts row: the interior ports', beta's -d / T
//           segment_apply_modes(seg, m0, m1)     q and v over [m0, m1)
//           segment_apply_ports(seg, a0, a1)     flow_end (fused: and next_free) of the ports [a0, a1);
//                                                the first unit (holding port 0) the marks' byte
//
// The decisions. free_run and apply_run choose a kernel per segment; every unit of a pass makes the
// same choice, from values that no unit of the pass writes, so all agree wherever they run. The free
// pass reads the caller's row of known efforts and the marks: the precomputed sums when kNextFree
// is set, the step is not audited (Full) and every known effort is zero (one to three ports); else
// the free kernel, with its effort term when a double effort is != 0.0, the values then rounded to T
// (with zero efforts the variant without the term runs, since fmadd(y0, +0, -0) would turn an
// increment of -0 into +0). The apply reads its efforts row and, fused, this step's known efforts row,
// and takes the variant from their doubles as apply_run does.
//
// The precomputed handshake. A fused apply writes no dv; its port-range units write the next step's
// free sums (next_free), and its first sets both marks, the byte's one writer in the apply. The
// next free pass takes the sums as free_run does: its mode-range units do no mode work and write no
// dv, and its port-range units add the sums to flow_now. dv is then stale, so the fused apply's
// mode-range units recompute the increment from q and v, as step_modes does
// (kernels::step_mode_range takes no dv). A change through the bank in between clears the byte
// (touch), as before. Four ports keep their two passes: the apply's mode ranges read the dv the free
// pass's stored, and kNextFree stays clear.
//
// The whole-segment cases. Where free_run or apply_run runs another kernel than the split one, the
// segment's first mode-range unit, the one whose range holds slot 0 (m0 = 0 < m1), runs that whole
// body and the pass's other units do nothing (an empty range [0, 0) holds no slot: it is not the
// first, so a partition that has one still runs the body once): an audited apply, whose dissipation
// is one chain in mode order (apply_run's audited body: the end flows, the bank's audit, kNextFree clear),
// and an effort that is not finite in T, which runs on the segment's own modes ("Non-finite efforts"
// above) with the rows, next_free and the byte as the run kernels write them. An audited step's free
// pass is split as any other, in full (Full: the audited apply reads its dv).
//
// What stays with the caller: the partition (mode ranges on multiples of block_modes(P), the last
// ending at the padded length; port ranges that cover the ports; any range may be empty, and an empty
// one does nothing; neither is checked here), the phases and their counts, and loading the string's
// R0 onto its host after its free terms (a Cluster's fold unit). No asleep mask: a Cluster passes
// none.
//
// String sleep: built here, not used. Both run kernels take a per-segment `asleep` mask
// (nullable) and treat a flagged segment exactly as ModalBank treats a sleeping bank: no mode work
// and zero free flows, and a nonzero effort wakes it (the mask's byte cleared, the bank woken) and
// runs the step from its state at rest. No Cluster passes a mask: a piano sleeps as a whole
// (assemblies/piano.hpp), so sleep string by string (ADR-0002 3.3 to 3.9) is not built,
// Cluster::prepare() locks every string bank's sleep, and run_free and run_apply pass nullptr; the
// tests drive the mask directly.
//
// Not here: the bank's model and phases (modal_bank.hpp); the kernels' lanes, signs, padding and
// addressing (mode_kernels.hpp); the hybrid relation and the dashpot's elimination (cb_string.hpp);
// which strings form runs, the solve between the phases, and the boundary's advance onto the host's
// velocity (cluster.hpp); which host port a string attaches to, as on the two-axis bridge, whose
// strings' polarizations attach to two host degrees of freedom (assemblies/bridge.hpp): the layout
// does not care, and the host elimination and its cost are the Cluster's; sub-stepped strings
// (cluster_substep.hpp): a layout string in a sub-stepped group takes the per-bank path at its own
// rate (its group's fast cluster forms no runs, its dashpot terms running on the group's committed
// records), and its segment keeps the half step of that rate (h_); which strings the parallel step
// splits, where their ranges' bounds fall and the counts between the phases (its job plan, ADR-0003
// 5.2); a string stepped per bank in units (modal_bank.hpp, "The range form").

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_kernels.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// The store of many Craig-Bampton strings' modes, and the run kernels over it (the overview). T is
/// the strings' sample type (sample_t). Life cycle: init carves the whole store from an arena at plan
/// time; each CBString::init(StringLayout&, ...) carves one segment (carve) and binds its bank there
/// (bank_storage); Cluster::prepare() finds the runs; per sample a Cluster calls free_run and
/// apply_run for each run. The layout owns no memory: its spans are views of the arena, which must
/// outlive it and every string carved from it. No synchronization: one thread at a time calls it
/// (the thread that builds the plan, then the one that steps the strings' cluster: the audio thread, or in
/// a job of several clusters the participant that claimed it), but for the units of a cluster's job, which
/// several participants run at once: each row's on its own strings' segments, and a split string's ranges on
/// one segment, each on slots or ports of its own (the range form).
template <class T>
class StringLayout {
 public:
  // =========================================================================================================
  // Sizes and the block layout (compile time)
  // =========================================================================================================

  /// The widest chunk of the fused kernels (8 slots, for one or two ports; 4 above). A segment is
  /// stored padded to its kernels' chunk, block_modes(P) slots, at most this many, so every segment
  /// starts at a multiple of four and has at most kSegmentAlign - 1 inert slots.
  static constexpr int kSegmentAlign = kernels::lanes_for<1>();
  /// Ports per string at most: three interior ports and beta, the fused kernels' range.
  /// Strings with more interior ports use arena storage and the per-bank path.
  static constexpr int kMaxPorts = 4;
  /// Whether runs of P-port segments use the fused pass (kernels::step_modes: one pass over
  /// the modes per sample, the next free pass precomputed): one to three ports, a damped
  /// string's hammer, damper and beta ports included. Four ports make the free pass and the apply
  /// pass of the bank kernels (step_modes serves at most three). Three ports had once run slower
  /// fused than in two passes; mode_kernels.hpp's step_modes says why, and why no longer.
  template <int P>
  static constexpr bool kFused = P <= 3;

  /// The columns of a block, in their order (each a chunk of block_modes(P) modes): q, v, ndk
  /// (-delta), ncq (-c_q), y0, then the weights of ports 0 to P - 1.
  enum Column : int {
    kQ = 0,  ///< q [m]: the modes' coordinates
    kV,      ///< v [m/s]: the modes' velocities
    kNdk,    ///< ndk = -delta: the per-step decay, negated
    kNcq,    ///< ncq = -c_q [1/s]: the position-to-velocity coupling, negated
    kY0,     ///< y0 [m/(N s)]: the velocity change per unit generalized force
    kW0      ///< port 0's weights; port a's column is kW0 + a
  };
  /// Columns per block of a segment with `ports` ports: q, v, ndk, ncq, y0 and the weights.
  static constexpr int block_columns(int ports) noexcept { return kW0 + ports; }
  /// Modes per block of a segment with `ports` ports: the fused kernels' chunk, 8 for one or two
  /// ports and 4 for three or four (ModalBank::block_modes).
  static constexpr std::size_t block_modes(int ports) noexcept { return ModalBank<T>::block_modes(ports); }
  /// Elements per block of a segment with `ports` ports, block_modes(ports) block_columns(ports):
  /// the stride of its block columns.
  static constexpr std::size_t block_stride(int ports) noexcept {
    return block_modes(ports) * static_cast<std::size_t>(block_columns(ports));
  }

  // =========================================================================================================
  // Construction and plan time: capacity, sizes, init
  // =========================================================================================================

  /// What init makes room for: the segments, their modes and their widest port count.
  struct Capacity {
    int strings = 0;        ///< segments (one per string, polarizations counted separately)
    int modes = 0;          ///< modes over all strings, unpadded
    int ports = kMaxPorts;  ///< ports per string at most (interior ports + beta), 1..kMaxPorts
  };

  /// An uninitialized layout (initialized() is false: no store) until init.
  StringLayout() noexcept = default;
  /// Not copyable: a copy would be a second view of the same store, and the strings carved from it
  /// point at this one.
  StringLayout(const StringLayout&) = delete;
  StringLayout& operator=(const StringLayout&) = delete;

  /// Whether init takes capacity c on a target whose std::size_t holds at most size_max:
  /// counts non-negative, ports in [1, kMaxPorts], the padded slot count (at most
  /// modes + strings (kSegmentAlign - 1)) within int, and every element and byte count, and
  /// their sum, within size_max. Plan time (constexpr).
  static constexpr bool capacity_fits(
      const Capacity& c, std::size_t size_max = std::numeric_limits<std::size_t>::max()) noexcept {
    return storage_bytes(c, size_max).ok;
  }

  /// Arena bytes init needs for capacity c (exactly what it uses), or SIZE_MAX for a capacity
  /// it refuses. Plan time.
  static constexpr std::size_t required_bytes(const Capacity& c) noexcept {
    const ByteSum s = storage_bytes(c, std::numeric_limits<std::size_t>::max());
    return s.ok ? s.total : std::numeric_limits<std::size_t>::max();
  }

  /// Carve the store from the arena: room for c.strings segments holding c.modes modes in
  /// all, each with at most c.ports ports, every slot zeroed. initialized() only once init has
  /// returned ok; every failure (invalid_argument for a capacity capacity_fits refuses,
  /// before the arena is touched; out_of_memory) leaves it uninitialized and empty. A layout
  /// re-initialized while strings still view it leaves those strings dangling: re-initialize
  /// them (and prepare their clusters) too. Every array is carved here and counted in
  /// storage_bytes, in the same order: an array added (a per-mode column a new kernel needs, say)
  /// goes in both. Plan time. Tests: "layout segments are aligned and padded, and the layout keeps
  /// to its capacity"; "layout capacity, refused inits and refused strings".
  Status init(Arena& arena, const Capacity& c) noexcept {
    // 1. Start uninitialized, so that every failure below leaves the layout so; refuse a capacity
    //    before the arena is touched.
    reset_uninitialized();
    if (!capacity_fits(c)) return Status::invalid_argument;
    const auto slots = static_cast<std::size_t>(slot_capacity(c));
    const auto S = static_cast<std::size_t>(c.strings);
    const auto pw = static_cast<std::size_t>(c.ports);
    const auto iw = static_cast<std::size_t>(interior_width(c.ports));
    // 2. Carve, in storage_bytes' order, each array value-initialized by the arena (zero for the
    //    plain types, the records their defaults): the blocks, the four contiguous columns at the
    //    slots, Y0, the seven port rows, the marks, the interior rows, and the per-segment
    //    records.
    hot_ = arena.alloc<T>(static_cast<std::size_t>(hot_capacity(c)));
    std::span<T>* const columns[] = {&dv_, &mass_, &stiff_, &diss_};
    for (std::span<T>* col : columns) *col = arena.alloc<T>(slots);
    Y0_ = arena.alloc<double>(S * pw * pw);
    std::span<double>* const rows[] = {&flow_now_, &flow_free_, &flow_end_, &ext_,
                                       &eff_,      &quiet_,     &next_free_};
    for (std::span<double>* r : rows) *r = arena.alloc<double>(S * pw);
    fresh_ = arena.alloc<std::uint8_t>(S);
    psi_ = arena.alloc<double>(S * iw);
    G_ = arena.alloc<double>(S * iw);
    ftilde_ = arena.alloc<double>(S * iw);
    bd_ = arena.alloc<CBBoundary>(S);
    offset_ = arena.alloc<int>(S + 1);
    modes_ = arena.alloc<int>(S);
    ports_ = arena.alloc<int>(S);
    hot_off_ = arena.alloc<std::size_t>(S);
    h_ = arena.alloc<T>(S);
    bank_ = arena.alloc<ModalBank<T>*>(S);
    dash_ = arena.alloc<CBDashpot>(S);
    // 3. An arena too small fails an allocation (an empty span; failed() stays set): forget the
    //    partial carving.
    if (arena.failed()) {
      reset_uninitialized();
      return Status::out_of_memory;
    }
    cap_ = c;  // initialized from here on
    pw_ = c.ports;
    iw_ = interior_width(c.ports);
    initialized_ = true;
    return Status::ok;
  }

  // =========================================================================================================
  // Queries: the store and its segments (any time; segment indices not checked)
  // =========================================================================================================

  /// init() has succeeded: the store is carved.
  [[nodiscard]] bool initialized() const noexcept { return initialized_; }
  /// The capacity init took ({0, 0, 1} while uninitialized).
  [[nodiscard]] const Capacity& capacity() const noexcept { return cap_; }
  /// Ports per string at most (the stride of the port rows).
  [[nodiscard]] int ports() const noexcept { return pw_; }
  /// Segments carved so far.
  [[nodiscard]] int strings() const noexcept { return n_seg_; }
  /// Modes carved so far (unpadded).
  [[nodiscard]] int modes_used() const noexcept { return modes_used_; }
  /// Slots used so far (padded): where the last segment ends.
  [[nodiscard]] int slots_used() const noexcept {
    return n_seg_ > 0 ? offset_[static_cast<std::size_t>(n_seg_)] : 0;
  }

  /// Segment g's first slot in the contiguous columns, a multiple of four.
  [[nodiscard]] int segment_offset(int g) const noexcept { return offset_[static_cast<std::size_t>(g)]; }
  /// Segment g's padded slot count: a multiple of block_modes(ports), at least its modes and fewer
  /// than its modes plus block_modes(ports).
  [[nodiscard]] int segment_slots(int g) const noexcept {
    return offset_[static_cast<std::size_t>(g) + 1] - offset_[static_cast<std::size_t>(g)];
  }
  /// Segment g's modes, unpadded (its string's bank's).
  [[nodiscard]] int segment_modes(int g) const noexcept { return modes_[static_cast<std::size_t>(g)]; }
  /// Segment g's ports, P: its interior ports and beta.
  [[nodiscard]] int segment_ports(int g) const noexcept { return ports_[static_cast<std::size_t>(g)]; }
  /// Segment g's first block, for tests of the alignment: q of its first mode.
  [[nodiscard]] const T* segment_q(int g) const noexcept {
    return hot_.data() + hot_off_[static_cast<std::size_t>(g)];
  }
  /// Column c of segment g's blocks (Column: kW0 + a for port a's weights) over its slots, for
  /// tests: slot k (mode k, or padding from segment_modes(g) on) at [k].
  [[nodiscard]] ModeColumn<const T> segment_column(int g, int c) const noexcept {
    const int P = segment_ports(g);
    return ModeColumn<const T>(segment_q(g) + column_at(P, c), block_stride(P), block_modes(P));
  }
  /// Segment g's dv over its slots (padding included), as the last free pass stored it, for tests.
  [[nodiscard]] std::span<const T> segment_dv(int g) const noexcept {
    return std::span<const T>(dv_).subspan(static_cast<std::size_t>(segment_offset(g)),
                                           static_cast<std::size_t>(segment_slots(g)));
  }
  /// Segment g's precomputed free sum of port a (next_free: the last fused apply's), for tests.
  [[nodiscard]] double segment_next_free(int g, int a) const noexcept {
    return next_free_[static_cast<std::size_t>(g) * static_cast<std::size_t>(pw_) +
                      static_cast<std::size_t>(a)];
  }
  /// Whether segment g's precomputed free sums still hold (kNextFree), for tests.
  [[nodiscard]] bool segment_fresh(int g) const noexcept {
    return holds_next_free(static_cast<std::size_t>(g));
  }
  /// Whether every one of the segments [first, first + count) moves on as its last apply_run left it: of no
  /// string of them were the modes, the boundary's state or constants, the constraint mode or the dashpot's
  /// port set since (kUntouched on each; the overview's "The precomputed free pass and the marks"). False for
  /// a segment that no apply_run has stepped yet. One pass over the marks' bytes: a Cluster asks it for each
  /// run before each sample (cluster_live.hpp). Per sample, real-time safe. Test: test_live_set.cpp's "live
  /// set: a layout string's marks tell every change since its last step".
  [[nodiscard]] bool untouched(int first, int count) const noexcept BDSM_NONBLOCKING {
    const std::uint8_t* const marks = fresh_.data() + static_cast<std::size_t>(first);
    unsigned all = kUntouched;
    for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i) all &= marks[i];
    return all != 0;
  }

  /// Whether string s's storage is still this layout's segment: carved here, and its bank not
  /// re-initialized elsewhere since (str.bank().init(...) rebinds the bank alone). A Cluster
  /// runs only such strings through the run kernels (Cluster::build_runs). Test: "a string whose
  /// bank left its layout runs on the per-bank path".
  [[nodiscard]] bool holds(const CBString<T>& s) const noexcept {
    const int g = s.layout_segment();
    if (s.layout() != this || g < 0 || g >= n_seg_) return false;
    const auto gu = static_cast<std::size_t>(g);
    // The segment records this bank, and the bank still points at the segment's marks (an init
    // anywhere else leaves it pointing elsewhere, or nowhere), with the segment's sizes.
    return bank_[gu] == &s.bank() && s.bank().fresh_ == &fresh_[gu] && s.bank().modes() == modes_[gu] &&
           s.bank().ports() == ports_[gu];
  }

  // =========================================================================================================
  // Per sample: the run kernels (no allocation, no locks, BDSM_NONBLOCKING)
  // =========================================================================================================
  // Each advances the segments [first, first + count), all with P ports, one after another; per
  // segment it does what the string's own bank and CBString do in that phase, through the same
  // functions, on the layout's rows. A Cluster calls free_run in its step 1 and apply_run in its step
  // 6, for every run (cluster.hpp: run_free, run_apply).

  /// The default per-segment callback of free_run: nothing.
  struct NoCallback {
    /// Does nothing with segment i's boundary record.
    void operator()(int, const CBBoundary&) const noexcept BDSM_NONBLOCKING {}
  };
  /// The default dashpot choice of free_run: no segment's dashpot runs.
  struct NoDashpot {
    /// -1 for every segment: no dashpot's free terms.
    int operator()(int) const noexcept BDSM_NONBLOCKING { return -1; }
  };

  /// Free pass of the segments [first, first + count), each with P ports (P - 1 interior
  /// ports, beta last), then each string's free hybrid terms: what ModalBank::free_pass and
  /// CBString::hybrid_free do for each of them, bit for bit up to the sign of a zero sum ("Zero
  /// signs" above). Known efforts on the interior ports: row i at ext + i ext_stride (P - 1
  /// values; nullptr: none; beta's is zero). After segment first + i is done, done(i, its
  /// boundary record) runs (a Cluster adds R0 to its host there, in string order).
  ///
  /// With Dash, dash_of(i) names the port of the dashpot of segment first + i whose free terms
  /// the caller's step runs, or -1 for none, and free_run adds those terms after the segment's
  /// hybrid terms, asleep or not, as hybrid_free does for an engaged dashpot (CBString::
  /// dashpot_free, on the layout's rows and the segment's dashpot record). free_run never reads
  /// a record's c or port to decide: whether a dashpot runs is the caller's one decision, for
  /// its free terms here and for its effort before apply_run (a Cluster: StringSlot::dash_port,
  /// so that a change of c outside the commit hook cannot run one without the other). Without
  /// Dash, dash_of is not called and no dashpot record is read.
  ///
  /// A segment whose last apply_run precomputed this pass (kFused, Audit false, no bank call
  /// since: its `fresh` flag) and that has no external effort now takes the precomputed free
  /// sums and does no mode work; otherwise the free kernel runs and stores dv (on the padded
  /// segment, or on its own modes if an external effort is not finite in T: "Non-finite
  /// efforts" above). Full (an audited step: apply_run<P, true> reads dv) runs the kernel on
  /// every segment.
  ///
  /// asleep (nullable, indexed by segment): the segments whose banks sleep, treated as
  /// ModalBank::free_pass treats a sleeping bank: no mode work and zero free flows, or woken
  /// by a nonzero effort, which clears the byte and runs the step from the state at rest.
  /// Cluster step 1, per sample; real-time safe.
  template <int P, bool Full, bool Dash = false, class Done = NoCallback, class DashOf = NoDashpot>
  void free_run(int first, int count, const double* ext, std::size_t ext_stride, std::uint8_t* asleep,
                Done&& done = Done{}, DashOf&& dash_of = DashOf{}) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    static_assert(!Dash || P >= 2, "a dashpot is on an interior port");
    constexpr int PI = P - 1;  // interior ports; beta is port PI
    const auto pw = static_cast<std::size_t>(pw_);
    const auto iw = static_cast<std::size_t>(iw_);
    for (int i = 0; i < count; ++i) {
      // Segment g's port rows, the bank's own (its Storage views them), at stride ports().
      const auto g = static_cast<std::size_t>(first) + static_cast<std::size_t>(i);
      double* const fn = flow_now_.data() + g * pw;
      double* const ff = flow_free_.data() + g * pw;
      const double* const fe = flow_end_.data() + g * pw;
      double* const ex = ext_.data() + g * pw;
      const double* const xr = ext != nullptr ? ext + static_cast<std::size_t>(i) * ext_stride : nullptr;
      // 1. As ModalBank::free_pass: the start flow is the last end flow, exactly; the known efforts
      //    are kept (the interior ports' from row i, beta's zero), noting whether any is nonzero.
      bool has_ext = false;
      for (int a = 0; a < P; ++a) {
        fn[a] = fe[a];
        const double x = (xr != nullptr && a < PI) ? xr[a] : 0.0;
        ex[a] = x;
        has_ext = has_ext || x != 0.0;
      }
      // 2. Asleep, as a sleeping bank's free_pass. With a known effort: wake, and run the step from
      //    the state at rest. Without: no mode work, zero free flows, the precomputed sums void
      //    (the bank's free_pass voids them too), and the string's terms from those rows.
      if (asleep != nullptr && asleep[g] != 0) {
        if (has_ext) {
          wake(g, asleep);  // the state is at rest: the step runs from it
        } else {
          for (int a = 0; a < P; ++a) ff[a] = 0.0;
          fresh_[g] = static_cast<std::uint8_t>(fresh_[g] & ~unsigned{kNextFree});
          CBString<T>::hybrid_terms(bd_[g], PI, psi_.data() + g * iw, ex, ff, fn, ftilde_.data() + g * iw);
          if constexpr (Dash) {
            const int d = dash_of(i);
            if (d >= 0) dashpot_terms<P>(g, d);
          }
          done(i, bd_[g]);
          continue;
        }
      }
      // 3. The free sums: precomputed by the last fused apply_run and still fresh, with no known
      //    effort and no audit, flow_free = flow_now + those sums, as the bank's free_pass adds its
      //    own.
      if (kFused<P> && !Full && !has_ext && holds_next_free(g)) {
        const double* const pre = next_free_.data() + g * pw;
        for (int a = 0; a < P; ++a) ff[a] = fn[a] + pre[a];
      } else {
        // Else the free kernel over the padded segment (whole chunks: no tail), the block columns
        // at their offsets in the segment's blocks, the stride known at compile time; it writes dv.
        const auto off = static_cast<std::size_t>(offset_[g]);
        const auto n = static_cast<std::size_t>(offset_[g + 1]) - off;
        const T* const b = block(g);
        const T* wp[P];
        T e[P];
        double out[P];
        for (int a = 0; a < P; ++a) {
          wp[a] = b + column_at(P, kW0 + a);
          e[a] = static_cast<T>(ex[a]);
        }
        if (!has_ext)
          kernels::free_modes<T, P, false, false>(
              n, dv_.data() + off, b + column_at(P, kQ), b + column_at(P, kV), b + column_at(P, kNdk),
              b + column_at(P, kNcq), b + column_at(P, kY0), wp, e, h_[g], out, Blocks<P>{});
        else if (finite_efforts<P>(e)) [[likely]]
          kernels::free_modes<T, P, true, false>(
              n, dv_.data() + off, b + column_at(P, kQ), b + column_at(P, kV), b + column_at(P, kNdk),
              b + column_at(P, kNcq), b + column_at(P, kY0), wp, e, h_[g], out, Blocks<P>{});
        else
          free_own_modes<P>(g, wp, e, out);  // the bank's form: the padding never meets the effort
        for (int a = 0; a < P; ++a) ff[a] = fn[a] + out[a];
      }
      // 4. The string's free hybrid terms (R0, ftilde: as hybrid_free computes them), an engaged
      //    dashpot's terms when the caller's step runs them, then the caller's callback.
      CBString<T>::hybrid_terms(bd_[g], PI, psi_.data() + g * iw, ex, ff, fn, ftilde_.data() + g * iw);
      if constexpr (Dash) {
        const int d = dash_of(i);
        if (d >= 0) dashpot_terms<P>(g, d);
      }
      done(i, bd_[g]);
    }
  }

  /// Apply pass of the segments [first, first + count), each with P ports: the interior
  /// efforts of segment first + i at eff + i eff_stride (P - 1 values; nullptr: none) and its
  /// boundary velocity change delta_of(i) (beta effort CBString::beta_effort; delta_of is
  /// called once per segment, in order, before the segment's update: a Cluster computes the
  /// string's reaction there), then the mode update: what CBString::apply_modes<Audit> does
  /// for each of them, bit for bit up to the sign of a zero sum ("Zero signs" above), with the
  /// bank's audit written as apply<true> writes it.
  /// The boundary itself is not advanced (the Cluster moves it onto the host's end-of-step
  /// velocity).
  ///
  /// Without Audit and with one to three ports (kFused), one fused pass per segment
  /// (kernels::step_modes) also computes the next step's free sums, which the next free_run
  /// takes if nothing touched the bank in between; with four ports the bank's apply
  /// kernel runs on the padded segment, reading the dv this step's free_run stored. A segment
  /// whose efforts (or, fused, external efforts) are not all finite in T runs on its own modes
  /// instead ("Non-finite efforts" above).
  ///
  /// With Audit it makes exactly the bank's call, on the unpadded modes, reading the dv that this
  /// step's free_run<P, true> stored: kernels::apply_modes_audited, the one out-of-line copy the
  /// bank's own apply<true> calls, with the same arguments. So the step's state, end flows and
  /// dissipation are the bank's, zero signs included. The dissipation is one double sum over the
  /// modes in order, written with bdsm::fmadd, which rounds alike in any loop (mode_kernels.hpp,
  /// apply_modes_audited); test_string_layout.cpp checks the audits bitwise.
  ///
  /// asleep as in free_run. The banks must have sleep disabled (a Cluster locks string banks):
  /// the quiet test of a bank with sleep enabled is not run here. Cluster step 6, per sample;
  /// real-time safe.
  template <int P, bool Audit, class Delta>
  void apply_run(int first, int count, const double* eff, std::size_t eff_stride, Delta&& delta_of,
                 std::uint8_t* asleep) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    constexpr int PI = P - 1;
    const auto pw = static_cast<std::size_t>(pw_);
    for (int i = 0; i < count; ++i) {
      // Segment g's boundary record and port rows, the bank's own.
      const auto g = static_cast<std::size_t>(first) + static_cast<std::size_t>(i);
      const CBBoundary& bd = bd_[g];
      double* const ef = eff_.data() + g * pw;
      double* const fe = flow_end_.data() + g * pw;
      const double* const ex = ext_.data() + g * pw;
      const double* const er = eff != nullptr ? eff + static_cast<std::size_t>(i) * eff_stride : nullptr;
      // 1. The boundary velocity change, then the efforts as CBString::apply_modes builds them: the
      //    interior ports' from row i, beta's -delta / T (CBString::beta_effort).
      const double delta = delta_of(i);
      bool has_e = false;
      for (int a = 0; a < P; ++a) {
        const double x = a < PI ? (er != nullptr ? er[a] : 0.0) : CBString<T>::beta_effort(bd, delta);
        ef[a] = x;
        has_e = has_e || x != 0.0;
      }
      // 2. Asleep, as a sleeping bank's apply. Without an effort nothing moves (an audited step
      //    records an all-zero audit; the precomputed sums are void); with one, wake and integrate it
      //    from the state at rest.
      if (asleep != nullptr && asleep[g] != 0) {
        if (!has_e) {
          if constexpr (Audit) bank_[g]->audit_ = BankStepAudit{};
          fresh_[g] = kUntouched;
          continue;
        }
        wake(g, asleep);
      }
      // 3. The segment's block columns and its efforts, rounded to T as the bank rounds them.
      const auto off = static_cast<std::size_t>(offset_[g]);
      T* const b = block(g);
      const T* wp[P];
      T e[P];
      for (int a = 0; a < P; ++a) {
        wp[a] = b + column_at(P, kW0 + a);
        e[a] = static_cast<T>(ef[a]);
      }
      if constexpr (Audit) {
        // 4a. The bank's audited kernel on blocked columns (its stride given at run time): the one
        //     copy the bank's own apply<true> calls too, on the bank's own modes (unpadded).
        const auto n = static_cast<std::size_t>(modes_[g]);
        double out[P];
        const kernels::Blocked<> blocked{block_stride(P)};
        const double diss =
            has_e ? kernels::apply_modes_audited<T, P, true>(n, b + column_at(P, kQ), b + column_at(P, kV),
                                                             dv_.data() + off, b + column_at(P, kY0),
                                                             diss_.data() + off, wp, e, h_[g], out, blocked)
                  : kernels::apply_modes_audited<T, P, false>(n, b + column_at(P, kQ), b + column_at(P, kV),
                                                              dv_.data() + off, b + column_at(P, kY0),
                                                              diss_.data() + off, wp, e, h_[g], out, blocked);
        // The end flows, and the bank's audit as its apply<true> writes it (ModalBank::step_audit on
        // the segment's rows; bd.T is the bank's step, 1 / fs computed alike). No free sums were
        // precomputed: the next free_run runs the kernel.
        for (int a = 0; a < P; ++a) fe[a] = out[a];
        bank_[g]->audit_ = ModalBank<T>::step_audit(P, bd.T, ex, ef, flow_now_.data() + g * pw,
                                                    flow_free_.data() + g * pw, fe, diss);
        fresh_[g] = kUntouched;
      } else if constexpr (!kFused<P>) {
        // 4b. Four ports: the bank's apply kernel on the padded segment, reading the dv this step's
        //     free_run stored.
        const auto n = static_cast<std::size_t>(offset_[g + 1]) - off;
        double out[P];
        if (!has_e)
          kernels::apply_modes<T, P, false, false, false>(n, b + column_at(P, kQ), b + column_at(P, kV),
                                                          dv_.data() + off, b + column_at(P, kY0),
                                                          diss_.data() + off, wp, e, h_[g], out, Blocks<P>{});
        else if (finite_efforts<P>(e)) [[likely]]
          kernels::apply_modes<T, P, true, false, false>(n, b + column_at(P, kQ), b + column_at(P, kV),
                                                         dv_.data() + off, b + column_at(P, kY0),
                                                         diss_.data() + off, wp, e, h_[g], out, Blocks<P>{});
        else
          apply_own_modes<P>(g, wp, e, out);  // the bank's form: the padding never meets the effort
        for (int a = 0; a < P; ++a) fe[a] = out[a];
        fresh_[g] = kUntouched;
      } else {
        // 4c. One to three ports: one fused pass over the padded segment applies this step's known
        //     efforts x (the free increment is recomputed, not loaded) and its efforts e, and stores
        //     the next step's free sums in next_free.
        const auto n = static_cast<std::size_t>(offset_[g + 1]) - off;
        T x[P];
        bool has_x = false;
        for (int a = 0; a < P; ++a) {
          x[a] = static_cast<T>(ex[a]);
          has_x = has_x || ex[a] != 0.0;
        }
        double* const pre = next_free_.data() + g * pw;
        T* const qs = b + column_at(P, kQ);
        T* const vs = b + column_at(P, kV);
        const T* const ndks = b + column_at(P, kNdk);
        const T* const ncqs = b + column_at(P, kNcq);
        const T* const y0s = b + column_at(P, kY0);
        constexpr Blocks<P> blocks{};
        // x and e are zero where there is no effort, so they are checked whole. Both halves
        // are needed: this kernel applies x as well as e, and a non-finite x need not reach e
        // (on a string with no host the beta effort stays finite, its boundary velocity change
        // being zero: tests/cpp/test_string_layout.cpp, [nonfinite], Hosts::even).
        if (!finite_efforts<P>(x) || !finite_efforts<P>(e)) [[unlikely]] {
          step_own_modes<P>(g, has_x, has_e, wp, x, e, fe, pre);  // the bank's form, as in free_run
        } else {
          // The four variants: whether a known effort and a solved effort act, fixed at compile time
          // so that a step without one skips its sums.
          if (has_x) {
            if (has_e)
              kernels::step_modes<T, P, true, true, false>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], fe,
                                                           pre, blocks);
            else
              kernels::step_modes<T, P, true, false, false>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], fe,
                                                            pre, blocks);
          } else {
            if (has_e)
              kernels::step_modes<T, P, false, true, false>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], fe,
                                                            pre, blocks);
            else
              kernels::step_modes<T, P, false, false, false>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], fe,
                                                             pre, blocks);
          }
        }
        // next_free holds from here until a bank call, another apply_run or an asleep step voids it.
        fresh_[g] = kNextFree | kUntouched;
      }
    }
  }

  // =========================================================================================================
  // Per sample: one segment's step in units, the range form (no allocation, no locks, BDSM_NONBLOCKING)
  // =========================================================================================================
  // The overview's "The range form" says what each unit does, the order a step takes them in, and why
  // the step they make is free_run's and apply_run's for the segment, bit for bit. Each takes segment
  // seg with P ports (its segment_ports), as the run kernels take a run of them, and does one unit's
  // share of a pass: a mode-range unit the slots [m0, m1) of the padded segment, a port-range unit the
  // ports [a0, a1), the string-wide work once per pass. No asleep mask: a Cluster passes none.

  /// The free pass of segment seg over its slots [m0, m1): a mode-range unit. It decides the pass as
  /// free_run does, alike in every unit (free_path): with the sums the last fused apply precomputed
  /// (one to three ports, not Full, no known effort, kNextFree set) it does nothing, and dv keeps
  /// what it held; else it stores the free kernel's dv over [m0, m1) of the padded segment
  /// (kernels::free_mode_range on the blocks, no tail), with the known efforts' term when one is
  /// nonzero. With a known effort that is not finite in T the first unit, the one whose range holds
  /// slot 0 (m0 = 0 < m1), runs free_run's whole segment body instead, its rows included ("Non-finite
  /// efforts" above), and the others do nothing. xr: the row of the interior ports' P - 1 known
  /// efforts (nullable: none; beta's is zero), as free_run takes it. m0 <= m1: multiples of
  /// block_modes(P) in [0, segment_slots(seg)], unchecked; an empty range does nothing. Per sample,
  /// Cluster step 1; real-time safe. Test: test_string_ranges.cpp.
  template <int P, bool Full>
  void segment_free_modes(int seg, int m0, int m1, const double* xr) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    const auto g = static_cast<std::size_t>(seg);
    // 1. The pass's decision, from values no unit of it writes (the caller's row, the marks).
    double x[P];
    T e[P];
    const FreePath path = free_path<P, Full>(g, xr, x, e);
    // 2. The free kernel over the unit's slots of the padded segment: dv for each, padding included.
    const T* const b = block(g);
    const T* wp[P];
    for (int a = 0; a < P; ++a) wp[a] = b + column_at(P, kW0 + a);
    T* const dv = dv_.data() + static_cast<std::size_t>(offset_[g]);
    const auto i0 = static_cast<std::size_t>(m0);
    const auto i1 = static_cast<std::size_t>(m1);
    switch (path) {
      case FreePath::precomputed:  // the port-range units take next_free: no mode work, no dv
        break;
      case FreePath::kernel:
        kernels::free_mode_range<T, P, false, false>(i0, i1, dv, b + column_at(P, kQ), b + column_at(P, kV),
                                                     b + column_at(P, kNdk), b + column_at(P, kNcq),
                                                     b + column_at(P, kY0), wp, e, h_[g], Blocks<P>{});
        break;
      case FreePath::kernel_effort:
        kernels::free_mode_range<T, P, true, false>(i0, i1, dv, b + column_at(P, kQ), b + column_at(P, kV),
                                                    b + column_at(P, kNdk), b + column_at(P, kNcq),
                                                    b + column_at(P, kY0), wp, e, h_[g], Blocks<P>{});
        break;
      case FreePath::own_modes:  // 3. free_run's whole segment body, by the first unit alone
        // The first unit holds slot 0: an empty range [0, 0) must not run the body a second time
        // (test_string_ranges.cpp's partitions with empty ranges).
        if (m0 == 0 && m1 > 0) free_whole_segment<P>(g, x, e, wp);
        break;
    }
  }

  /// The free pass of segment seg for its ports [a0, a1): a port-range unit. With the pass decided as
  /// segment_free_modes decides it, each of its ports' free sum, over every slot of the padded segment
  /// (the padding included, as free_run sums it: "Zero signs" above) from the dv the mode-range units
  /// stored, or the sum the last fused apply precomputed (next_free); then the port's rows, as
  /// free_run writes them: flow_now = flow_end, exactly; the known effort (a -0 kept); flow_free =
  /// flow_now + the sum, in double. With a known effort that is not finite in T it does nothing: the
  /// first mode-range unit wrote every row. Writes nothing of another port's. xr as in
  /// segment_free_modes; 0 <= a0 <= a1 <= P, unchecked (an empty range does nothing). Per sample,
  /// Cluster step 1, after the free pass's mode-range units; real-time safe.
  template <int P, bool Full>
  void segment_free_ports(int seg, int a0, int a1, const double* xr) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    const auto g = static_cast<std::size_t>(seg);
    const auto pw = static_cast<std::size_t>(pw_);
    // 1. The pass's decision, as every unit of it makes it.
    double x[P];
    T e[P];
    const FreePath path = free_path<P, Full>(g, xr, x, e);
    if (path == FreePath::own_modes) return;
    // 2. The unit's sums: precomputed, or each port's over the padded segment's every slot.
    double out[P] = {};
    if (path == FreePath::precomputed) {
      const double* const pre = next_free_.data() + g * pw;
      for (int a = a0; a < a1; ++a) out[a] = pre[a];
    } else {
      const T* const b = block(g);
      const T* wp[P];
      for (int a = 0; a < P; ++a) wp[a] = b + column_at(P, kW0 + a);
      kernels::free_port_range<T, P, false>(static_cast<std::size_t>(segment_slots(seg)), a0, a1,
                                            dv_.data() + static_cast<std::size_t>(offset_[g]), wp, out,
                                            Blocks<P>{});
    }
    // 3. The unit's rows, in free_run's expressions.
    double* const fn = flow_now_.data() + g * pw;
    double* const ff = flow_free_.data() + g * pw;
    const double* const fe = flow_end_.data() + g * pw;
    double* const ex = ext_.data() + g * pw;
    for (int a = a0; a < a1; ++a) {
      fn[a] = fe[a];
      ex[a] = x[a];
      ff[a] = fn[a] + out[a];
    }
  }

  /// The free pass's string-wide work for segment seg, once per pass after its port-range units: the
  /// string's free hybrid terms (CBString::hybrid_terms: v_b_now, R0 and ftilde, from the rows the
  /// units wrote), then, for dash_port >= 0, the free terms of its dashpot on that port
  /// (CBString::dashpot_free, on the layout's rows and the segment's dashpot record), as free_run adds
  /// them for a segment whose dash_of names that port. -1: no dashpot (the only value with one port).
  /// A Cluster's fold unit calls it, then loads the string's R0 onto its host row. Per sample, Cluster
  /// step 1; real-time safe.
  template <int P>
  void segment_free_terms(int seg, int dash_port) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    const auto g = static_cast<std::size_t>(seg);
    const auto pw = static_cast<std::size_t>(pw_);
    const auto iw = static_cast<std::size_t>(iw_);
    CBString<T>::hybrid_terms(bd_[g], P - 1, psi_.data() + g * iw, ext_.data() + g * pw,
                              flow_free_.data() + g * pw, flow_now_.data() + g * pw, ftilde_.data() + g * iw);
    if constexpr (P >= 2) {
      if (dash_port >= 0) dashpot_terms<P>(g, dash_port);
    }
  }

  /// The apply's string-wide work for segment seg, once per pass before its mode-range units: the
  /// segment's efforts row as apply_run writes it, the interior ports' from er (P - 1 values; nullptr:
  /// none) and beta's from the boundary velocity change delta (CBString::beta_effort, -delta / T). Every
  /// unit of the apply reads the row, and none writes it. A Cluster's fold unit calls it after the
  /// string's reaction. Per sample, Cluster step 6; real-time safe.
  template <int P>
  void segment_apply_efforts(int seg, const double* er, double delta) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    constexpr int PI = P - 1;
    const auto g = static_cast<std::size_t>(seg);
    double* const ef = eff_.data() + g * static_cast<std::size_t>(pw_);
    for (int a = 0; a < P; ++a)
      ef[a] = a < PI ? (er != nullptr ? er[a] : 0.0) : CBString<T>::beta_effort(bd_[g], delta);
  }

  /// The apply of segment seg over its slots [m0, m1): a mode-range unit. From the efforts row
  /// (segment_apply_efforts) and, with one to three ports, this step's known efforts (the row the free
  /// pass wrote), every unit decides the apply as apply_run does (apply_whole): the update of the
  /// unit's slots, by the fused pass's per-mode work with one to three ports (kernels::step_mode_range:
  /// the increment recomputed from q and v, the known efforts' term, then the solved ones'; no dv read
  /// or written) or by the two-pass apply's with four (kernels::apply_mode_range: this step's dv, then
  /// the solved efforts' term), the variant from the doubles. Audited, or with an effort that is not
  /// finite in T, the first unit, the one whose range holds slot 0 (m0 = 0 < m1), runs apply_run's
  /// whole segment body instead (the update, the end flows, the audit or the precomputed sums, and
  /// the marks), and the others do nothing. Bounds as in segment_free_modes. Per sample, Cluster
  /// step 6, after segment_apply_efforts; real-time safe.
  template <int P, bool Audit>
  void segment_apply_modes(int seg, int m0, int m1) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    const auto g = static_cast<std::size_t>(seg);
    // 1. The pass's decision, from rows no unit of the apply writes.
    T x[P];
    T e[P];
    bool has_x = false;
    bool has_e = false;
    if (apply_whole<P, Audit>(g, x, has_x, e, has_e)) {
      // By the first unit alone, the one holding slot 0: an empty range [0, 0) would run the audited
      // apply or the non-finite step a second time (test_string_ranges.cpp's empty ranges).
      if (m0 == 0 && m1 > 0) apply_whole_segment<P, Audit>(g, x, has_x, e, has_e);
      return;
    }
    // 2. The update of the unit's slots, the variant fixed at compile time as apply_run fixes it.
    T* const b = block(g);
    const T* wp[P];
    for (int a = 0; a < P; ++a) wp[a] = b + column_at(P, kW0 + a);
    T* const q = b + column_at(P, kQ);
    T* const v = b + column_at(P, kV);
    const T* const y0 = b + column_at(P, kY0);
    const auto i0 = static_cast<std::size_t>(m0);
    const auto i1 = static_cast<std::size_t>(m1);
    if constexpr (kFused<P>) {
      const T* const ndk = b + column_at(P, kNdk);
      const T* const ncq = b + column_at(P, kNcq);
      if (has_x) {
        if (has_e)
          kernels::step_mode_range<T, P, true, true, false>(i0, i1, q, v, ndk, ncq, y0, wp, x, e, h_[g],
                                                            Blocks<P>{});
        else
          kernels::step_mode_range<T, P, true, false, false>(i0, i1, q, v, ndk, ncq, y0, wp, x, e, h_[g],
                                                             Blocks<P>{});
      } else {
        if (has_e)
          kernels::step_mode_range<T, P, false, true, false>(i0, i1, q, v, ndk, ncq, y0, wp, x, e, h_[g],
                                                             Blocks<P>{});
        else
          kernels::step_mode_range<T, P, false, false, false>(i0, i1, q, v, ndk, ncq, y0, wp, x, e, h_[g],
                                                              Blocks<P>{});
      }
    } else {
      const T* const dv = dv_.data() + static_cast<std::size_t>(offset_[g]);
      if (has_e)
        kernels::apply_mode_range<T, P, true, false>(i0, i1, q, v, dv, y0, wp, e, h_[g], Blocks<P>{});
      else
        kernels::apply_mode_range<T, P, false, false>(i0, i1, q, v, dv, y0, wp, e, h_[g], Blocks<P>{});
    }
  }

  /// The apply of segment seg for its ports [a0, a1): a port-range unit. With the apply decided as
  /// segment_apply_modes decides it, each port's end flow, the sum of the v+ the mode-range units
  /// stored over every slot of the padded segment, written to flow_end, and with one to three ports
  /// also its next free sum (the next step's free increment recomputed from the stored q+ and v+,
  /// kernels::step_port_range) to next_free, as apply_run's fused pass writes both. The first unit,
  /// the one holding port 0 (a0 = 0 < a1), writes the marks as apply_run does: both after the fused
  /// pass (the next free pass may take the sums), kUntouched alone after the two-pass apply. Audited, or with
  /// an effort that is not finite in T, it does nothing: the first mode-range unit ran the segment whole.
  /// Writes nothing of another port's; 0 <= a0 <= a1 <= P, unchecked (an empty range does nothing). Per
  /// sample, Cluster step 6, after the apply's mode-range units; real-time safe.
  template <int P, bool Audit>
  void segment_apply_ports(int seg, int a0, int a1) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    const auto g = static_cast<std::size_t>(seg);
    const auto pw = static_cast<std::size_t>(pw_);
    // 1. The pass's decision, as every unit of it makes it.
    T x[P];
    T e[P];
    bool has_x = false;
    bool has_e = false;
    if (apply_whole<P, Audit>(g, x, has_x, e, has_e)) return;
    // 2. The unit's sums over the padded segment's every slot, into its ports' rows.
    const T* const b = block(g);
    const T* wp[P];
    for (int a = 0; a < P; ++a) wp[a] = b + column_at(P, kW0 + a);
    const auto n = static_cast<std::size_t>(segment_slots(seg));
    double* const fe = flow_end_.data() + g * pw;
    if constexpr (kFused<P>) {
      kernels::step_port_range<T, P, false>(n, a0, a1, b + column_at(P, kQ), b + column_at(P, kV),
                                            b + column_at(P, kNdk), b + column_at(P, kNcq), wp, h_[g], fe,
                                            next_free_.data() + g * pw, Blocks<P>{});
      // 3. The marks' one writer in the apply, the unit holding port 0 (an empty range [0, 0)
      //    is not it): next_free holds once every unit is done.
      if (a0 == 0 && a1 > 0) fresh_[g] = kNextFree | kUntouched;
    } else {
      double out[P] = {};
      kernels::apply_port_range<T, P, false>(n, a0, a1, b + column_at(P, kV), wp, out, Blocks<P>{});
      for (int a = a0; a < a1; ++a) fe[a] = out[a];
      if (a0 == 0 && a1 > 0) fresh_[g] = kUntouched;
    }
  }

 private:
  // =========================================================================================================
  // Internals
  // =========================================================================================================

  // CBString::init(StringLayout&, ...) carves its segment (carve), binds its bank there
  // (bank_storage), and takes the segment's rows and records.
  friend class CBString<T>;

  // -- Byte counts: init, required_bytes, capacity_fits -----------------------------------------------------

  /// A sum of arena byte counts that stops (ok false) once a count, a product of counts, a
  /// byte count or the sum would pass the limit (as Cluster's). Compile time or plan time.
  struct ByteSum {
    std::size_t limit = 0;  ///< the largest total allowed (the target's size_max)
    std::size_t total = 0;  ///< bytes so far, each allocation as Arena::bytes_for counts it
    bool ok = true;         ///< no count has passed the limit
    /// Add `times` allocations of a b objects of U, each as Arena::bytes_for counts it (rounded up
    /// to Arena::kAlign).
    template <class U>
    constexpr void add(std::size_t a, std::size_t b = 1, std::size_t times = 1) noexcept {
      // a b must not overflow, and its bytes plus the rounding's slack (kAlign - 1) must stay within
      // the limit, so that bytes_for below cannot overflow.
      if (!ok || (b != 0 && a > limit / b) || a * b > (limit - (Arena::kAlign - 1)) / sizeof(U)) {
        ok = false;
        return;
      }
      // `times` such allocations must fit in what the limit leaves.
      const std::size_t block = Arena::bytes_for<U>(a * b);
      if (block != 0 && times > (limit - total) / block) {
        ok = false;
        return;
      }
      total += times * block;
    }
  };

  /// The interior rows' stride for `ports` ports: ports - 1 interior ports, at least one (a
  /// one-port string has none but keeps one slot, as CBString's arena init does).
  static constexpr int interior_width(int ports) noexcept { return ports > 1 ? ports - 1 : 1; }

  // -- The marks (ModalBank::Storage::fresh; the overview's "The precomputed free pass and the marks") ------

  /// The next free pass that the last fused apply precomputed still holds.
  static constexpr std::uint8_t kNextFree = ModalBank<T>::kNextFree;
  /// The string is as its last apply_run left it.
  static constexpr std::uint8_t kUntouched = ModalBank<T>::kUntouched;
  /// Whether segment g's precomputed free sums (next_free) still hold.
  [[nodiscard]] bool holds_next_free(std::size_t g) const noexcept BDSM_NONBLOCKING {
    return (fresh_[g] & unsigned{kNextFree}) != 0;
  }

  // -- The block layout's addressing ------------------------------------------------------------------------

  /// Elements every segment's first block is aligned to: Arena::kAlign bytes.
  static constexpr std::size_t kBlockAlign = Arena::kAlign / sizeof(T);
  /// P-port segments' block addressing in the kernels (mode_kernels.hpp), the stride known.
  template <int P>
  using Blocks = kernels::Blocked<block_stride(P)>;
  /// Column c's offset in a block of a segment with `ports` ports.
  static constexpr std::size_t column_at(int ports, int c) noexcept {
    return block_modes(ports) * static_cast<std::size_t>(c);
  }
  /// Segment g's first block.
  [[nodiscard]] T* block(std::size_t g) const noexcept { return hot_.data() + hot_off_[g]; }

  /// Slots the capacity needs at most: every segment padded by up to kSegmentAlign - 1. In
  /// 64 bits; capacity_fits keeps it within int.
  static constexpr long long slot_capacity(const Capacity& c) noexcept {
    return static_cast<long long>(c.modes) + static_cast<long long>(c.strings) * (kSegmentAlign - 1);
  }

  /// Elements of the block store the capacity needs at most (for a capacity whose slot count
  /// capacity_fits keeps within int): block_columns(c.ports) per slot (a segment's padded slots
  /// are whole blocks, block_columns(ports) elements per slot, fewer for fewer ports), and every
  /// segment's first block aligned to kBlockAlign. In 64 bits.
  static constexpr std::uint64_t hot_capacity(const Capacity& c) noexcept {
    return static_cast<std::uint64_t>(slot_capacity(c)) * static_cast<std::uint64_t>(block_columns(c.ports)) +
           static_cast<std::uint64_t>(c.strings) * (kBlockAlign - 1);
  }

  /// Everything init carves for capacity c, in its order, counted against size_max (ok false for
  /// a capacity init refuses).
  static constexpr ByteSum storage_bytes(const Capacity& c, std::size_t size_max) noexcept {
    // A limit below one alignment unit fits nothing (and would wrap ByteSum's slack).
    ByteSum s{size_max, 0, size_max >= Arena::kAlign};
    // The capacity init refuses: a negative count, a port count outside [1, kMaxPorts], or more
    // slots than int holds with kSegmentAlign to spare (carve rounds a segment's modes up in int).
    if (c.strings < 0 || c.modes < 0 || c.ports < 1 || c.ports > kMaxPorts ||
        slot_capacity(c) > std::numeric_limits<int>::max() - kSegmentAlign) {
      s.ok = false;
      return s;
    }
    // The blocks' element count, counted in 64 bits, within size_max before it is converted.
    if (hot_capacity(c) > size_max) {
      s.ok = false;
      return s;
    }
    const auto slots = static_cast<std::size_t>(slot_capacity(c));
    const auto S = static_cast<std::size_t>(c.strings);
    const auto pw = static_cast<std::size_t>(c.ports);
    const auto iw = static_cast<std::size_t>(interior_width(c.ports));
    s.template add<T>(static_cast<std::size_t>(hot_capacity(c)));  // the blocks
    s.template add<T>(slots, 1, 4);                                // dv, mass, stiff, diss
    s.template add<double>(S, pw * pw);                            // Y0 (pw^2 cannot overflow: pw <= 4)
    s.template add<double>(S, pw, 7);  // flow_now, flow_free, flow_end, ext, eff, quiet, next_free
    s.template add<std::uint8_t>(S);   // fresh
    s.template add<double>(S, iw, 3);  // psi, G, ftilde
    s.template add<CBBoundary>(S);
    s.template add<int>(S + 1);      // offsets
    s.template add<int>(S, 1, 2);    // modes, ports
    s.template add<std::size_t>(S);  // block offsets
    s.template add<T>(S);            // h
    s.template add<ModalBank<T>*>(S);
    s.template add<CBDashpot>(S);
    return s;
  }

  // -- Carving a segment, and its bank's storage (plan time: CBString::init) --------------------------------

  /// A new segment for `modes` modes with `ports` ports (the next slots, padded, and the next
  /// blocks): its index, or -1 if the layout is not initialized, full (segments or modes), or
  /// ports is outside [1, ports()].
  int carve(int modes, int ports) noexcept {
    if (!initialized_ || modes < 1 || ports < 1 || ports > pw_ || n_seg_ >= cap_.strings ||
        modes > cap_.modes - modes_used_)
      return -1;
    // The slots: the modes rounded up to whole chunks of the segment's kernels.
    const auto g = static_cast<std::size_t>(n_seg_);
    const int chunk = static_cast<int>(block_modes(ports));
    const int padded = (modes + chunk - 1) / chunk * chunk;
    // The blocks: within the store by hot_capacity's count (a check that cannot fail).
    const std::size_t first = (hot_used_ + kBlockAlign - 1) / kBlockAlign * kBlockAlign;
    const std::size_t size = static_cast<std::size_t>(padded) / block_modes(ports) * block_stride(ports);
    if (first > hot_.size() || size > hot_.size() - first) return -1;
    hot_off_[g] = first;
    hot_used_ = first + size;
    // Every slot's negated coefficients -0, the negation of an inert slot's zero coefficients
    // (mode_kernels.hpp, "Signs"; ndk and ncq are adjacent in a block); the bank's init writes its
    // modes' own.
    const std::size_t L = block_modes(ports);
    for (std::size_t b = first; b < first + size; b += block_stride(ports))
      for (std::size_t k = 0; k < 2 * L; ++k) hot_[b + column_at(ports, kNdk) + k] = -T(0);
    // The segment's record: its slots end where the next segment's begin.
    offset_[g + 1] = offset_[g] + padded;
    modes_[g] = modes;
    ports_[g] = ports;
    modes_used_ += modes;
    return n_seg_++;
  }

  /// The bank storage of segment g: its block columns (over its blocks, with their stride), its
  /// modes' slots of the other columns (unpadded) and its port rows. Each block column is a span
  /// from its first chunk in the segment's first block to the end of the segment's blocks, which
  /// covers the extent of its modes (ModeColumn::extent); Y0 and the port rows are the segment's, at
  /// the capacity's strides (the bank uses their first P^2 and P entries); and the marks.
  typename ModalBank<T>::Storage bank_storage(int seg) noexcept {
    const auto g = static_cast<std::size_t>(seg);
    const auto off = static_cast<std::size_t>(offset_[g]);
    const auto n = static_cast<std::size_t>(modes_[g]);
    const auto pw = static_cast<std::size_t>(pw_);
    const std::size_t stride = block_stride(ports_[g]);
    const std::span<T> blocks(block(g),
                              static_cast<std::size_t>(segment_slots(seg)) / block_modes(ports_[g]) * stride);
    typename ModalBank<T>::Storage s;
    s.block_stride = stride;
    const int P = ports_[g];
    s.q = blocks.subspan(column_at(P, kQ));
    s.v = blocks.subspan(column_at(P, kV));
    s.ndk = blocks.subspan(column_at(P, kNdk));
    s.ncq = blocks.subspan(column_at(P, kNcq));
    s.y0 = blocks.subspan(column_at(P, kY0));
    for (int a = 0; a < P; ++a) s.w[a] = blocks.subspan(column_at(P, kW0 + a));
    s.dv = dv_.subspan(off, n);
    s.mass = mass_.subspan(off, n);
    s.stiff = stiff_.subspan(off, n);
    s.diss = diss_.subspan(off, n);
    s.Y0 = Y0_.subspan(g * pw * pw, pw * pw);
    s.flow_now = flow_now_.subspan(g * pw, pw);
    s.flow_free = flow_free_.subspan(g * pw, pw);
    s.flow_end = flow_end_.subspan(g * pw, pw);
    s.ext = ext_.subspan(g * pw, pw);
    s.eff = eff_.subspan(g * pw, pw);
    s.quiet = quiet_.subspan(g * pw, pw);
    s.fresh = &fresh_[g];
    return s;
  }

  // -- Per-segment helpers of the run kernels ---------------------------------------------------------------

  /// Wake segment g's sleeping bank on an effort, as ModalBank does: the mask's byte cleared and
  /// the bank's asleep mark (ModalBank::wake; its state is already at rest).
  void wake(std::size_t g, std::uint8_t* asleep) noexcept BDSM_NONBLOCKING {
    asleep[g] = 0;
    if (bank_[g] != nullptr) bank_[g]->wake();
  }

  /// The free terms of segment g's dashpot on port d (0 <= d < P - 1, the port free_run's caller
  /// names), after the segment's hybrid terms: what CBString::hybrid_free adds for an engaged
  /// dashpot (CBString::dashpot_free), from the layout's rows (psi, ftilde, the start flows,
  /// and the bank's Y0 from row d on, whose stride is the segment's port count P, as the bank's:
  /// ModalBank::Y0_row) and the segment's dashpot record, whose c and port it does not read. (Whether it is a
  /// pair the record says: only set_dashpot_port changes that, and leaves a record whose terms are zero.)
  template <int P>
  void dashpot_terms(std::size_t g, int d) noexcept BDSM_NONBLOCKING {
    const auto pw = static_cast<std::size_t>(pw_);
    const auto iw = static_cast<std::size_t>(iw_);
    const auto du = static_cast<std::size_t>(d);
    const double* const y_d = Y0_.data() + g * pw * pw + du * static_cast<std::size_t>(P);
    CBString<T>::dashpot_free(bd_[g], dash_[g], d, P - 1, psi_.data() + g * iw, y_d,
                              flow_now_.data() + g * pw, ftilde_.data() + g * iw);
  }

  // -- A step with a non-finite effort ("Non-finite efforts" above) -----------------------------------------
  // The kernel on the segment's own modes with the scalar tail, as the bank runs it (same function,
  // same lanes), so the padding never meets the effort. Out of line: a finite step never runs it.

  /// Whether every effort a kernel would apply is finite in T (a double effort beyond T's
  /// range is infinite once cast).
  template <int P>
  static bool finite_efforts(const T (&e)[P]) noexcept BDSM_NONBLOCKING {
    bool finite = true;
    for (int a = 0; a < P; ++a) finite = finite && std::isfinite(e[a]);
    return finite;
  }

  /// free_run's kernel for segment g with external efforts e not all finite: free_modes over the
  /// segment's own modes, with the scalar tail; it writes dv for those modes only.
  template <int P>
  BDSM_NOINLINE void free_own_modes(std::size_t g, const T* const* wp, const T* e,
                                    double* out) noexcept BDSM_NONBLOCKING {
    const auto off = static_cast<std::size_t>(offset_[g]);
    const T* const b = block(g);
    kernels::free_modes<T, P, true, true>(static_cast<std::size_t>(modes_[g]), dv_.data() + off,
                                          b + column_at(P, kQ), b + column_at(P, kV), b + column_at(P, kNdk),
                                          b + column_at(P, kNcq), b + column_at(P, kY0), wp, e, h_[g], out,
                                          Blocks<P>{});
  }

  /// apply_run's two-pass kernel (four ports) for segment g with efforts e not all
  /// finite: apply_modes over the segment's own modes, with the scalar tail.
  template <int P>
  BDSM_NOINLINE void apply_own_modes(std::size_t g, const T* const* wp, const T* e,
                                     double* out) noexcept BDSM_NONBLOCKING {
    const auto off = static_cast<std::size_t>(offset_[g]);
    T* const b = block(g);
    kernels::apply_modes<T, P, true, false, true>(
        static_cast<std::size_t>(modes_[g]), b + column_at(P, kQ), b + column_at(P, kV), dv_.data() + off,
        b + column_at(P, kY0), diss_.data() + off, wp, e, h_[g], out, Blocks<P>{});
  }

  /// apply_run's fused kernel (one to three ports) for segment g when its external efforts x or
  /// its efforts e are not all finite: step_modes over the segment's own modes, with the scalar
  /// tail. out_next over the own modes equals the padded run's next free sums (each inert slot
  /// adds -0 to them, which changes no lane: "Zero signs" above), so the next free_run may take it.
  template <int P>
  BDSM_NOINLINE void step_own_modes(std::size_t g, bool has_x, bool has_e, const T* const* wp, const T* x,
                                    const T* e, double* out_end, double* out_next) noexcept BDSM_NONBLOCKING {
    const auto n = static_cast<std::size_t>(modes_[g]);
    T* const b = block(g);
    T* const qs = b + column_at(P, kQ);
    T* const vs = b + column_at(P, kV);
    const T* const ndks = b + column_at(P, kNdk);
    const T* const ncqs = b + column_at(P, kNcq);
    const T* const y0s = b + column_at(P, kY0);
    constexpr Blocks<P> blocks{};
    // A non-finite effort is nonzero, so has_x or has_e holds.
    if (has_x && has_e)
      kernels::step_modes<T, P, true, true, true>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], out_end,
                                                  out_next, blocks);
    else if (has_x)
      kernels::step_modes<T, P, true, false, true>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], out_end,
                                                   out_next, blocks);
    else
      kernels::step_modes<T, P, false, true, true>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], out_end,
                                                   out_next, blocks);
  }

  // -- The range form's decisions and whole-segment bodies (the segment_ units) -----------------------------
  // Every unit of a pass makes its pass's decision on values that no unit of the pass writes, so all
  // decide alike wherever they run; where free_run or apply_run runs another kernel than the split
  // one, the first mode-range unit runs it, as these bodies (the overview's "The range form").

  /// How a segment's free pass runs, as free_run decides it (free_path).
  enum class FreePath : std::uint8_t {
    precomputed,    ///< the sums the last fused apply stored (next_free): no mode work, no dv
    kernel,         ///< the free kernel over the padded segment, with no known effort
    kernel_effort,  ///< the free kernel over the padded segment, with the known efforts' term
    own_modes,      ///< a known effort not finite in T: free_run's whole segment body, its own modes
  };

  /// Segment g's free pass as free_run decides it: the known efforts x from the caller's row xr (the
  /// interior ports'; beta's +0; xr nullable), each rounded to T in e; the precomputed sums with one to
  /// three ports, not Full, no known effort (x != 0.0 on the doubles) and kNextFree set; else the
  /// free kernel, with the efforts' term when one is nonzero, or the own modes when one is not finite
  /// in T. Reads the marks, which no unit of a free pass writes.
  template <int P, bool Full>
  FreePath free_path(std::size_t g, const double* xr, double (&x)[P],
                     T (&e)[P]) const noexcept BDSM_NONBLOCKING {
    bool has_ext = false;
    for (int a = 0; a < P; ++a) {
      x[a] = (xr != nullptr && a < P - 1) ? xr[a] : 0.0;
      e[a] = static_cast<T>(x[a]);
      has_ext = has_ext || x[a] != 0.0;
    }
    if (kFused<P> && !Full && !has_ext && holds_next_free(g)) return FreePath::precomputed;
    if (!has_ext) return FreePath::kernel;
    return finite_efforts<P>(e) ? FreePath::kernel_effort : FreePath::own_modes;
  }

  /// free_run's body for segment g with a known effort that is not finite in T (FreePath::own_modes),
  /// by the first mode-range unit: every port's flow_now and known effort, the free kernel on the
  /// segment's own modes with the scalar tail (free_own_modes: the padding never meets the effort),
  /// then every port's flow_free; the hybrid terms stay the fold unit's (segment_free_terms).
  template <int P>
  void free_whole_segment(std::size_t g, const double (&x)[P], const T (&e)[P],
                          const T* const* wp) noexcept BDSM_NONBLOCKING {
    const auto pw = static_cast<std::size_t>(pw_);
    double* const fn = flow_now_.data() + g * pw;
    double* const ff = flow_free_.data() + g * pw;
    const double* const fe = flow_end_.data() + g * pw;
    double* const ex = ext_.data() + g * pw;
    for (int a = 0; a < P; ++a) {
      fn[a] = fe[a];
      ex[a] = x[a];
    }
    double out[P];
    free_own_modes<P>(g, wp, e, out);
    for (int a = 0; a < P; ++a) ff[a] = fn[a] + out[a];
  }

  /// Segment g's apply as apply_run decides it: its efforts row rounded to T in e (has_e: one is
  /// nonzero, on the doubles) and its known efforts row, which the free pass wrote, in x (has_x).
  /// Returns whether the first mode-range unit runs the segment whole: audited, or with an effort that
  /// is not finite in T (x or e for the fused pass, e for the two-pass apply); else the units split it.
  /// Reads two rows that no unit of the apply writes.
  template <int P, bool Audit>
  bool apply_whole(std::size_t g, T (&x)[P], bool& has_x, T (&e)[P],
                   bool& has_e) const noexcept BDSM_NONBLOCKING {
    const auto pw = static_cast<std::size_t>(pw_);
    const double* const ef = eff_.data() + g * pw;
    const double* const ex = ext_.data() + g * pw;
    has_x = false;
    has_e = false;
    for (int a = 0; a < P; ++a) {
      x[a] = static_cast<T>(ex[a]);
      e[a] = static_cast<T>(ef[a]);
      has_x = has_x || ex[a] != 0.0;
      has_e = has_e || ef[a] != 0.0;
    }
    if constexpr (Audit)
      return true;
    else if constexpr (kFused<P>)
      return !finite_efforts<P>(x) || !finite_efforts<P>(e);
    else
      return has_e && !finite_efforts<P>(e);
  }

  /// apply_run's body for segment g where apply_whole says the first mode-range unit runs it, on the
  /// values apply_whole gave. Audited: the bank's audited kernel on the unpadded modes, reading the dv
  /// this step's free pass stored, then the end flows, the bank's audit and kNextFree clear (the one
  /// out-of-line kernel the bank's own apply<true> calls too). Else an effort is not finite in T: the
  /// kernel on the segment's own modes with the scalar tail, then with four ports the end flows and
  /// kNextFree clear, fused the end flows, the precomputed sums and kNextFree set. kUntouched is set in all.
  template <int P, bool Audit>
  void apply_whole_segment(std::size_t g, [[maybe_unused]] const T (&x)[P], [[maybe_unused]] bool has_x,
                           const T (&e)[P], [[maybe_unused]] bool has_e) noexcept BDSM_NONBLOCKING {
    const auto pw = static_cast<std::size_t>(pw_);
    T* const b = block(g);
    const T* wp[P];
    for (int a = 0; a < P; ++a) wp[a] = b + column_at(P, kW0 + a);
    double* const fe = flow_end_.data() + g * pw;
    if constexpr (Audit) {
      const auto n = static_cast<std::size_t>(modes_[g]);
      const auto off = static_cast<std::size_t>(offset_[g]);
      double out[P];
      const kernels::Blocked<> blocked{block_stride(P)};
      const double diss = has_e ? kernels::apply_modes_audited<T, P, true>(
                                      n, b + column_at(P, kQ), b + column_at(P, kV), dv_.data() + off,
                                      b + column_at(P, kY0), diss_.data() + off, wp, e, h_[g], out, blocked)
                                : kernels::apply_modes_audited<T, P, false>(
                                      n, b + column_at(P, kQ), b + column_at(P, kV), dv_.data() + off,
                                      b + column_at(P, kY0), diss_.data() + off, wp, e, h_[g], out, blocked);
      for (int a = 0; a < P; ++a) fe[a] = out[a];
      bank_[g]->audit_ =
          ModalBank<T>::step_audit(P, bd_[g].T, ext_.data() + g * pw, eff_.data() + g * pw,
                                   flow_now_.data() + g * pw, flow_free_.data() + g * pw, fe, diss);
      fresh_[g] = kUntouched;
    } else if constexpr (!kFused<P>) {
      double out[P];
      apply_own_modes<P>(g, wp, e, out);
      for (int a = 0; a < P; ++a) fe[a] = out[a];
      fresh_[g] = kUntouched;
    } else {
      step_own_modes<P>(g, has_x, has_e, wp, x, e, fe, next_free_.data() + g * pw);
      fresh_[g] = kNextFree | kUntouched;
    }
  }

  // -- The uninitialized state ------------------------------------------------------------------------------

  /// The uninitialized state (init's starting point and its failure result): no store, no
  /// segments, the capacity {0, 0, 1}.
  void reset_uninitialized() noexcept {
    initialized_ = false;
    cap_ = Capacity{0, 0, 1};
    pw_ = 1;
    iw_ = 1;
    n_seg_ = 0;
    modes_used_ = 0;
    hot_used_ = 0;
    std::span<T>* const columns[] = {&hot_, &dv_, &mass_, &stiff_, &diss_, &h_};
    for (std::span<T>* col : columns) *col = {};
    hot_off_ = {};
    std::span<double>* const doubles[] = {&Y0_,    &flow_now_,  &flow_free_, &flow_end_, &ext_,   &eff_,
                                          &quiet_, &next_free_, &psi_,       &G_,        &ftilde_};
    for (std::span<double>* d : doubles) *d = {};
    fresh_ = {};
    bd_ = {};
    dash_ = {};
    offset_ = {};
    modes_ = {};
    ports_ = {};
    bank_ = {};
  }

  // =========================================================================================================
  // State and storage: the data members (views of the arena; empty while uninitialized)
  // =========================================================================================================

  bool initialized_ = false;  ///< init has succeeded
  Capacity cap_{0, 0, 1};     ///< the capacity init took ({0, 0, 1} while uninitialized)
  int pw_ = 1;                ///< port row stride: the capacity's ports
  int iw_ = 1;                ///< interior row stride: interior_width of the capacity's ports
  int n_seg_ = 0;             ///< segments carved
  int modes_used_ = 0;        ///< modes carved, unpadded
  /// The blocks (q, v, ndk, ncq, y0 and the weights of each chunk of block_modes(P) slots), segment g's
  /// from hot_off_[g], and the elements carved so far.
  std::span<T> hot_;
  std::span<std::size_t> hot_off_;  ///< per segment: its first block's element in hot_ (64-byte aligned)
  std::size_t hot_used_ = 0;        ///< elements of hot_ carved so far
  /// The columns outside the blocks, at the segments' slots.
  std::span<T> dv_, mass_, stiff_, diss_;
  /// Per segment, its bank's Y0 (a block of ports()^2) and port rows (row g, stride ports()):
  /// flow_now, flow_free, flow_end, ext, eff, quiet, the bank's own through its Storage.
  std::span<double> Y0_, flow_now_, flow_free_, flow_end_, ext_, eff_, quiet_;
  /// Per segment: the next step's free sums from the last fused apply (row g, stride ports()).
  std::span<double> next_free_;
  /// Per segment, its marks (ModalBank::Storage::fresh), which any change through the bank clears. kNextFree:
  /// next_free_ still holds; set by the fused apply, cleared by every other apply_run and by an asleep step.
  /// kUntouched: the string is as its last apply_run left it; set by every apply_run.
  std::span<std::uint8_t> fresh_;
  /// Per segment, its CBString's interior rows (row g, stride iw_): psi, the constraint mode at each
  /// interior port; G, the hybrid relation's G_i; ftilde, this step's free interior flows.
  std::span<double> psi_, G_, ftilde_;
  std::span<CBBoundary> bd_;  ///< per segment, its CBString's boundary record (CBString::bd_ points here)
  /// offset_ (strings + 1 entries): segment g's slots are [offset_[g], offset_[g + 1]); modes_ and
  /// ports_: its modes (unpadded) and its port count P.
  std::span<int> offset_, modes_, ports_;
  /// Per segment, its bank's half step h = T/2, rounded to T as the bank rounds its own: each
  /// segment steps at its bank's rate.
  std::span<T> h_;
  /// Per segment, its string's bank (holds() checks it; the audited and asleep paths write through
  /// it).
  std::span<ModalBank<T>*> bank_;
  /// Per segment: the string's dashpot record (CBString::dash_ points here), so that a run's
  /// dashpot terms read neighbouring records rather than every string object. Last, here and
  /// in the arena, so that it moves none of the members the runs without a dashpot read.
  std::span<CBDashpot> dash_;
};

// ===========================================================================================================
// CBString::init on a layout (declared in cb_string.hpp)
// ===========================================================================================================

/// The string carved from a layout (declared, and documented, in cb_string.hpp): its `modes` modes
/// become one padded segment with interior_ports + 1 ports, its bank a view of the segment, and its
/// boundary record, dashpot record and interior rows the layout's. Plan time.
template <class T>
Status CBString<T>::init(StringLayout<T>& layout, int modes, int interior_ports, double fs_hz) noexcept {
  // 1. Back to the string's own records, with nothing carved.
  reset_storage();
  // 2. Validate everything before carving, so a refused init consumes no segment. The bank's
  //    init with no ports leaves it uninitialized without touching any storage.
  const bool interior_ok = interior_ports >= 0 && interior_ports <= kMaxInterior;
  if (!interior_ok || modes < 1 || !(fs_hz > 0.0) || !std::isfinite(fs_hz) || !layout.initialized() ||
      interior_ports + 1 > layout.ports()) {
    (void)bank_.init(typename ModalBank<T>::Storage{}, 0, 0, fs_hz);
    return Status::invalid_argument;
  }
  // 3. The segment; a full layout refuses with out_of_memory, the bank left uninitialized as above.
  const int g = layout.carve(modes, interior_ports + 1);
  if (g < 0) {
    (void)bank_.init(typename ModalBank<T>::Storage{}, 0, 0, fs_hz);
    return Status::out_of_memory;
  }
  // 4. The bank on its segment (ModalBank::init(Storage)): it zeroes its own modes' elements and its
  //    rows, then gives its modes unit masses and -0 coefficients; the padding it leaves as carved.
  if (Status s = bank_.init(layout.bank_storage(g), modes, interior_ports + 1, fs_hz); s != Status::ok)
    return s;
  // 5. The string's interior rows and records: the layout's, the rows zeroed; then the segment's
  //    half step and bank, which the runs and holds() read.
  const auto gu = static_cast<std::size_t>(g);
  const auto iw = static_cast<std::size_t>(layout.iw_);
  psi_ = layout.psi_.subspan(gu * iw, iw);
  G_ = layout.G_.subspan(gu * iw, iw);
  ftilde_ = layout.ftilde_.subspan(gu * iw, iw);
  for (double* row : {psi_.data(), G_.data(), ftilde_.data()})
    for (std::size_t i = 0; i < iw; ++i) row[i] = 0.0;
  bd_ = &layout.bd_[gu];
  dash_ = &layout.dash_[gu];                           // no dashpot (finish_init)
  layout.h_[gu] = static_cast<T>(0.5 * bank_.step());  // the bank's own half step, rounded alike
  layout.bank_[gu] = &bank_;
  layout_ = &layout;
  segment_ = g;
  finish_init(interior_ports, fs_hz);
  return Status::ok;
}

}  // namespace bdsm
