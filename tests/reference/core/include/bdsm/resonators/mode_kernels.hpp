#pragma once
// -- Resonators / mode kernels: the loops over a bank's modes, written once for every backend ---------------
// OBJECT:    the loops that advance a bank's modes one sample and form its port flows: for one to four
//            ports the free pass (free_modes), the apply (apply_modes, and its one out-of-line
//            audited copy apply_modes_audited) and, for one to three, both fused in one pass
//            (step_modes); for more ports the flow sums (dot_block). ModalBank runs them on its own
//            modes, StringLayout's run kernels on many strings' modes at once: one set of loops, so
//            both compute the same values. And the range form of the one- to four-port passes, for
//            a string whose step several threads share: mode-range units (the per-mode work over a
//            range of slots) and port-range units (some ports' flow sums over every slot).
// INVARIANT: every sum has one order, written in the source: a flow sum in chunks of L modes, lane l
//            taking the modes l, l + L, l + 2L, ... in order, one multiply-add each, the lanes
//            combined by a fixed pairwise tree; the dissipation one chain in mode order; so, in a
//            build, every vector width and either addressing, contiguous or blocked, gives the same
//            bits (a NaN compared as a NaN); the free increment negates no result, so the sign of an
//            exact zero is the source's in every build (-0 for a mode at rest; +0 for zero terms of
//            opposite signs, or an exact cancellation); inert padding changes no value of a sum (with
//            finite efforts), at most a zero's sign; the range form's units, in any partition of the
//            slots into whole-chunk ranges and of the ports into ranges (an empty range does
//            nothing), give the whole kernel's every state, dv and sum bit for bit, signed zeros
//            included (a NaN as a NaN); the kernels never allocate, lock or call the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  test: test_simd.cpp's "the layer's kernels equal the scalar kernels they replaced in
//            value, and with the negated columns bit for bit" (every kernel, port count, effort
//            combination and tail against frozen copies, and at width 1), "the kernels on blocked
//            columns equal the kernels on contiguous columns, bit for bit", "a padded run one inert
//            chunk short gives the full padding's values", "the sign of an exactly zero free
//            increment follows its terms on every backend", "the board's dot blocks equal the
//            four-port blocks they replaced, bit for bit", "the reduction tree has one fixed order on
//            every backend" and "the SIMD backend is the build's instruction-set level" (kWidthFor,
//            step_pass_vectors), on x86-64 also built at AVX2 as test_simd_avx2; the range form:
//            test_mode_ranges.cpp's "the range form gives the whole kernels' bits in every
//            partition of a short string", "the range form gives the whole kernels' bits in random
//            partitions of long strings", "the range kernels equal their width-1 instantiation, bit
//            for bit" and "a port-range unit sums the padding: constructed lanes of -0 show the
//            inert slots' +0", on x86-64 also built at AVX2 as test_mode_ranges_avx2;
//            test_string_layout.cpp (the run kernels against the per-bank path); the simd_guard test
//            (tests/cpp/simd_guard.cpp, check_simd_guard.py: each kernel's vector instructions,
//            the range form's included, counted in the build's object code); static: the
//            static_asserts on the lane and port counts, and BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0003 2.1, 2.2, 2.5 (Level 0, results bit for bit; the source order of a sum), 6.2
//            (the SIMD layer), 6.3 (blocks, padding, the negated columns), 4.4 item 3 (the board's
//            step split into mode-range items, a completion count and port-range items) and
//            15.3 item 4 (a sum split by ranges stays whole on one participant); ADR-0001 2.1, 2.4
//            (the update, the port contract); modal_bank.hpp (the model these loops run);
//            string_layout.hpp (the padded runs); bdsm/simd/simd.hpp (the vector types, "Bits");
//            bdsm/fp.hpp (fmadd).
//
// A modal bank advances its modes one sample in two phases (modal_bank.hpp, "One step, phase by
// phase"). The free pass computes each mode's increment with no solved effort, and the port flows
// that increment alone would give; once the junction solve has found the efforts, the apply adds
// their term and moves the state. These are the loops over the modes that do it.
//
// The update, in the kernels' names (ADR-0001 2.1; modal_bank.hpp derives it). Per mode the columns
// hold the state q [m] and v [m/s], ncq = -c_q and ndk = -delta (stored negated: "Signs" below),
// y0, and one weight w_a per port a; h = T/2, rounded to T. u_x = sum_a w_a x_a is the known
// efforts' generalized force, u = sum_a w_a e_a the solved efforts', each summed from +0 in port
// order.
//
//   free_modes    dv     = fmadd(ncq, fmadd(h, v, q), ndk v)   = -c_q (q + h v) - delta v
//                 dv     = fmadd(y0, u_x, dv)                   with known efforts (HasE)
//                 out[a] = sum_n w_an dv_n                      the free flow sums
//   apply_modes   d      = fmadd(y0, u, dv)                     with solved efforts (HasE); else dv
//                 v+     = v + d,   q+ = fmadd(h, v + v+, q)    the trapezoidal step
//                 out[a] = sum_n w_an v+_n                      the end flows
//                 diss   = sum_n dsp_n vbar_n^2, in double      Audit: the losses the audit books
//   step_modes    apply_modes' update, its dv recomputed from q and v (and x) instead of loaded;
//                 out_next[a] = sum_n w_an dv'_n, dv' the next step's free increment from q+ and v+
//   dot_block     out[b] = sum_n w_b[n] x[n], for B <= 8 ports  a board's flows (x: dv, or v+)
//
// with vbar = (v + v+) / 2 and dsp_n = 2 Sigma_n m_n T [kg], the bank's diss column. Each flow sum
// is formed in T and widened to double once. Who runs what, and when:
//
//   phase     kernel                            caller
//   2 free    free_modes<T, P, HasE>            ModalBank::free_pass; StringLayout::free_run
//   4 apply   apply_modes<T, P, HasE, false>    ModalBank::apply
//   4 apply   apply_modes_audited<T, P, HasE>   ModalBank::apply<true>; StringLayout::apply_run<P, true>
//   4 apply   step_modes<T, P, HasX, HasE>      StringLayout::apply_run
//   2 and 4   dot_block<T, B>                   ModalBank's generic path (more than four ports)
//   2 and 4   the range form ("The range form") StringLayout's segment units (a layout string
//                                               in a run); ModalBank's range units (a string bank)
//
// Lanes: the one order of every flow sum. A kernel walks the modes in chunks of L, L =
// lanes_for<P>(): 8 for one or two ports, 4 for three or four (register pressure). Mode i + l of a
// chunk goes on lane l, and each port's sum keeps one partial sum per lane: lane l accumulates the
// modes l, l + L, l + 2L, ... in order, one multiply-add each. At the end the lanes are combined by
// the fixed pairwise tree, ((a0 + a1) + (a2 + a3)) + ((a4 + a5) + (a6 + a7)) for eight lanes, in T,
// and the sum is widened to double once. A run that is not a whole number of chunks ends in a scalar
// tail, which puts mode chunk_end + l on lane l, the lane a longer run would give it. (The audited
// dissipation is no lane sum: one chain over the modes in mode order, in double, as the scalar
// kernels summed it; detail::dissipation.)
//
//   L = 4, N = 10 modes, one port    lane 0   lane 1   lane 2   lane 3
//                         chunk 0    m0       m1       m2       m3
//                         chunk 1    m4       m5       m6       m7
//                         tail       m8       m9
//   out = (a0 + a1) + (a2 + a3), a_l lane l's chain: fmadd(w_m, x_m, a_l) for its modes m in order
//
// Why one fixed order (Level 0). Floating-point addition is not associative: (a + b) + c and
// a + (b + c) can differ in the last bit, so a sum is reproducible only if its order is fixed.
// Level 0 (ADR-0003 2.1) is every result bit for bit, signed zeros included (a NaN compared as a
// NaN), whatever the thread count and the assignment of work; ADR-0003 2.5 holds the SIMD backends
// to it, and 2.2 makes "the modes in the kernel's fixed lane order" the source order of a port
// flow. So the order is written here, and every operation is one IEEE operation whose rounding the
// source decides. Every multiply-add is the layer's fmadd, bdsm::fmadd's rule (bdsm/fp.hpp): fused where
// the target has fast FMA (arm64), a rounded product then a rounded sum where it does not (x86-64
// without FMA), the same in every caller and on every compiler, and the build turns off the
// compiler's own contraction. Where fmadd fuses, the free increment fmadd(ncq, fmadd(h, v, q), ndk v)
// fuses the product (-c_q) (q + h v) and rounds (-delta) v first: the negation of the form clang
// contracted before, c_q (q + h v) + delta v. A sum's bits then follow from its values, the source's
// order and the build's fusing rule alone.
//
// Vectors (the SIMD layer: bdsm/simd/simd.hpp; ADR-0003 6.2, written for double first). A chunk's L
// lanes are J = L / W vectors of W lanes, W = simd::chunk_width<T, L>(), the backend's widest vector
// capped at L (NEON and SSE2: two doubles or four floats; AVX2: four doubles, or eight floats when
// L = 8; the scalar backend: one). Lane l of a chunk is lane l % W of vector l / W, and each vector
// holds its lanes' partial sums. Every vector operation is the IEEE operation lane by lane
// (simd.hpp, "Bits"), and simd::reduce_tree adds the lanes by the same tree, so a kernel gives, at
// every width, the bits of its own width-1 instantiation, the scalar reference: every value of the
// scalar loops these kernels replaced, and every bit, signed zeros included, of a frozen copy of
// those loops that reads the negated columns (test_simd.cpp checks every kernel against both copies
// and at width 1, in every build). The scalar tail runs the same per-mode functions on the layer's
// one-lane reference type, its lanes spilled from the vectors and added by the same tree.
//
// Why the partial sums stay in registers. The kernels hold a chunk's vectors in small arrays
// indexed by loop counters that BDSM_SIMD_UNROLL unrolls fully, so every index is a constant and the
// arrays can live in registers. The generic scalar loops did not achieve that in double: the
// precision study measured the three-port kernel at x2.73 of float's time, its partial sums in
// memory (artifacts/precision/precision-report.md). Inlined into StringLayout's runs, whole double
// chunks of the padded fused step still ran out of registers, so it takes a chunk's vectors in
// passes (step_pass_vectors, step_modes); the one variant that still spilled after that, the
// two-port double step with both effort kinds, takes one vector per pass since P5b, the step of
// ADR-0003's plan that built the block layout (kStepPassLiveDouble; docs/PROGRESS.md, question 8 of
// P5a, the step that wrote these kernels with the SIMD layer).
//
// Signs: why the decay coefficients are read negated (ncq = -c_q, ndk = -delta; ModalBank stores
// them so). The free increment is fmadd(ncq, q + h v, ndk v): no result is negated, so nothing is
// left for a compiler to fold, and the sign of an increment that is exactly zero (a zero product
// and a zero addend of opposite signs, or an exact cancellation) is the source's in every build and
// in every loop. Written -(c_q (q + h v) + delta v), as the scalar kernels and the first SIMD
// kernels (P5a's) had it, that sign was the compiler's: it may compute fneg(fma(a, b, c)) as the
// negated multiply-add fma(-a, b, -c) (FNMADD), +0 where IEEE negation gives -0, and compilers did
// so in scalar code (clang at every optimization level, GCC from -O1) while the vector loops kept
// the IEEE negation, so a build's zero signs followed which loops it vectorized (docs/PROGRESS.md,
// P5a's first finding). Negating an operand is exact, so fmadd(ncq, x, ndk v) is that negated
// multiply-add bit for bit: every value as before, and such a zero is +0 in every build, where the
// vector loops had stored -0 (a Level-1 change, the same equations rounded differently, here in the
// sign of some exact zeros only: approved on 2026-12-13, ADR-0003 6.3's third row;
// docs/PROGRESS.md, P5b). The negated columns of an inert or unset mode hold -0, the negation of
// its zero coefficients, so while its state is zero (q = v = +0) its increment stays -0,
// fmadd(-0, +0, -0 x +0), as before; so does a designed mode at rest, whose two terms are both -0
// (test_simd.cpp's "the sign of an exactly zero free increment follows its terms on every backend"
// pins these zeros and the +0).
//
// Padding (ADR-0003 6.3). StringLayout pads each segment with inert slots (every coefficient, weight
// and state +0, the negated coefficients -0) to its kernels' chunk, 4 slots for three or four ports
// and 8 for one or two, and its runs' sums are those of the segment so padded. They equal the
// unpadded segment's sums in value, because an inert slot adds an exact zero to every lane of each
// sum:
//   +0 x +0   to the end flows (its velocity stays +0), and to the free sums with a known effort
//             (its increment is then fmadd(+0, +0, -0) = +0);
//   +0 x -0   to the free sums without one, and to the next step's free sums (its increment is -0:
//             "Signs").
// A -0 product changes no lane. A +0 product turns a lane of -0 into +0, and lanes of -0 occur: with
// IEEE subnormals, a fused multiply-add whose exact result is negative but at most half the
// smallest subnormal rounds to -0 (unfused, the product rounds first, and a lane of +0 stays +0);
// under flush-to-zero, a result below the smallest normal is flushed to a zero of its sign. So the
// padded and unpadded sums agree in every value and may differ in the sign of a zero: the end flows
// and the free sums with a known effort, never the others. The same holds between padding to four
// and to eight slots. (P5b first kept eight-slot padding's zero signs for three- and four-port
// segments stored four slots short of them, by adding that chunk's +0 to the lanes; dropping it was
// a Level-1 change of signed zeros, approved on 2026-12-13: ADR-0003 6.3's second row;
// docs/PROGRESS.md, P5b.) Only with finite efforts: an inert slot's zero weight times an infinite
// or NaN effort is NaN, so StringLayout runs a step with a non-finite effort on the segment's own
// modes, with the scalar tail (string_layout.hpp, "Non-finite efforts").
//
// Addressing (ADR-0003 6.3): the same kernels on a layout string's blocks. Each kernel takes the base
// pointer of every column and an addressing policy for q, v, ndk, ncq, y0 and the weights:
//   Contig        mode n at p[n]: an arena bank's columns (the default).
//   Blocked<S>    StringLayout's blocks: each chunk of L modes of every such column lies in one block
//                 of S elements, mode n at p[(n / L) S + n % L]; S known at compile time in the runs,
//                 given at run time (Blocked<>{S}) on a layout string's own bank.
// dv and the dissipation coefficients dsp are contiguous in every caller (the layout keeps them out
// of the blocks). Only the loads and stores move: a chunk is a block, so its vectors hold the same
// modes on the same lanes, every lane makes the same operations in the same order, and the lanes are
// combined by the same tree. The scalar tail's modes lie in one block, contiguous in each column, so
// the tail runs the contiguous tail's loop on base pointers moved to that block: the same loop,
// which the compiler vectorizes alike. So a kernel on blocked columns gives a contiguous one's bits
// (test_simd.cpp checks it on every backend, a zero's sign included: no sign depends on which tail
// modes the compiler vectorizes, "Signs"). A block is the kernels' chunk, not four modes for every
// port count (ADR-0003 6.3's first row, amended on 2026-12-13): 4-mode blocks for one and two ports
// gave the same bits but slowed the runs of such strings (docs/PROGRESS.md, P5b).
//
// The kernels are free functions with restrict-qualified (BDSM_RESTRICT) parameters: the stores to dv,
// q and v must not alias the coefficient columns the loads read.
//
// The range form: one string's pass shared by several threads. The parallel step (ADR-0003 5.2) may
// split a one- to four-port string's pass among participants, as ADR-0003 4.4 item 3 splits the
// soundboard's step into mode-range and port-range items. A pass does two things: per mode, the
// update (dv, or q and v), and per port, a flow sum. The update can be cut anywhere, since each
// mode's values are its own; a sum cannot, since each lane is one chain over every mode in order, and
// a chain cut in pieces and rejoined is re-associated, which changes bits (ADR-0003 15.3 item 4: such
// a sum stays whole on one participant). So the range form splits each pass into two kinds of unit,
// run in two phases with a completion count between them:
//
//   pass               mode-range unit (writes)        port-range unit (sums, from the stored)
//   free               free_mode_range (dv)            free_port_range: w dv
//   apply, two-pass    apply_mode_range (q, v; reads   apply_port_range: w v+
//                      the free pass's dv)
//   apply, fused       step_mode_range (q, v)          step_port_range: w v+, and w dv' with
//                                                      dv' = increment(q+, v+)
//
// A mode-range unit does its kernel's per-mode work over the slots [m0, m1), and no sum. A port-range
// unit forms the sums of the ports [a0, a1), each port whole, over every slot. Each mode-range unit
// may run on another participant, in any order: their ranges are disjoint, and no value depends on
// another mode's.
//
// Why every unit gives the whole kernel's bits. Per mode, a mode-range unit evaluates the whole
// kernel's expressions with the same functions (detail::increment; detail::port_sum over all P ports
// from +0 in port order, zero efforts included; the layer's fmadd) on the same values, so every
// value it stores has the whole kernel's bits wherever the range's bounds fall. A port-range unit
// then forms each port's sum as the whole kernel does ("Lanes" above): L partial sums in T from +0,
// lane l taking the slots l, l + L, l + 2L, ... in order with one multiply-add each, the scalar
// tail's slot chunk_end + l on lane l, the lanes combined by the fixed tree in T and widened to
// double once. Its addends are the values the whole kernel added: dv and v+ as the mode-range units
// stored them (a store and a load keep every bit), and, for the fused apply, the next free increment
// dv' recomputed per slot from the stored q+ and v+, the expression step_modes forms in its
// registers from the same values. step_modes takes a chunk's vectors in passes (step_pass_vectors),
// each a whole subtree of the lane tree, and joins them by the tree over the passes: that is the
// tree over the L lanes, so the one tree here gives its bits at every pass count, on every backend.
//
// Bounds. A mode range that is not empty starts at a multiple of L (a block, on blocked columns) and
// runs whole chunks on the whole kernel's lanes; it ends at a multiple of L too, and the last that is
// not empty at a padded segment's padded length (no tail) or at a bank's own n (Tail: its last n % L
// slots in the scalar tail, as the whole kernel's). The port-range sums run over every slot, a padded
// segment's inert slots included, as the run kernels sum them: an inert slot adds +0 x +0 to the end
// flows and to the free sums with a known effort, which turns a lane of -0 into +0 ("Padding"), so a
// sum that skipped the padding could differ in a zero's sign. A range may be empty (m0 = m1 wherever
// it lies; a1 = a0): it does nothing. So a caller's first unit, which does what a pass does once, is
// the one whose range holds slot 0 (m0 = 0 < m1), not just any with m0 = 0.
//
// What stays with the caller (StringLayout's segment units and ModalBank's range units:
// string_layout.hpp and modal_bank.hpp, "The range form"): the variant (HasX and HasE, from whether
// the double efforts are nonzero, as the whole kernels' callers decide it, the values then cast to T:
// with zero efforts the variant without the effort term, since fmadd(y0, +0, -0) would turn an
// increment of -0 into +0); the completion count between the two phases; the precomputed free sums
// (StringLayout's next_free and its marks); the audited apply, whose dissipation is one chain in
// mode order and so runs whole (apply_modes_audited); and a non-finite effort on a padded segment,
// which runs the whole kernel on the segment's own modes ("Padding"). The fused apply's units read and
// write no dv, as step_modes writes none: after a precomputed free pass dv is stale, and
// step_mode_range does not take it.
//
// Not here: the model and the bank's phases (modal_bank.hpp); a bank's generic path for more than
// four ports, all but its flow sums (ModalBank: increment_kernel, effort_block_kernel, update_kernel);
// which strings run padded, and how a layout stores its blocks (string_layout.hpp); the vector types
// and their bits (bdsm/simd/simd.hpp); the sub-stepped keys' idle passes (substep_idle.hpp); which
// strings are split into units, where the ranges' bounds fall, and the counts between the phases
// (the parallel step's job plan, ADR-0003 5.2).

#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/mode_column.hpp"
#include "bdsm/simd/simd.hpp"

// BDSM_LANES_AS_LOOP, before a four-lane chunk's lane loop in scalar code written for the compiler's
// vectorizer: keep it a loop. clang unrolls a four-trip lane loop fully before its loop vectorizer
// runs, and its SLP vectorizer rebuilt the unrolled chunk from two-lane pieces with lane shuffles
// (about twice the instructions per mode in StringLayout's three-port runs before they used the SIMD
// layer); kept a loop, each operation is one four-lane vector. No core loop needs it now: the kernels
// below and the sub-stepped keys' idle passes (substep_idle.hpp) are written with the SIMD layer. The
// frozen copy of the idle pass that test_substep_idle.cpp checks against
// (tests/cpp/legacy_substep_idle.hpp) still uses it.
#if defined(__clang__)
#define BDSM_LANES_AS_LOOP _Pragma("clang loop unroll(disable)")
#else
#define BDSM_LANES_AS_LOOP
#endif

namespace bdsm::kernels {

// ===========================================================================================================
// Lanes, widths and addressing
// ===========================================================================================================

/// Accumulator lanes per port, L: eight for one or two ports, four above (register pressure: each
/// port keeps L partial sums, the fused step twice that). It is also the mode count of a layout
/// block (ModalBank::block_modes).
template <int P>
constexpr int lanes_for() noexcept {
  return P <= 2 ? 8 : 4;
}

/// Lanes per vector of the P-port kernels in T on this build's backend: simd::chunk_width<T,
/// lanes_for<P>()>(), the backend's widest vector capped at the chunk's L lanes.
template <class T, int P>
inline constexpr int kWidthFor = simd::chunk_width<T, lanes_for<P>()>();

/// Contiguous columns: mode n at p[n] (the kernels' default addressing: an arena bank's columns).
struct Contig {
  static constexpr bool kContiguous = true;  ///< the policy's kind, read at compile time
};

/// Columns stored in blocks of one chunk each (the kernel's L = lanes_for<P>() modes): mode n at
/// p[(n / L) stride + n % L]. S > 0 is the stride, known at compile time (StringLayout's runs);
/// Blocked<>{s} takes it at run time (a layout string's own bank). The stride is at least L.
template <std::size_t S = 0>
struct Blocked {
  static constexpr bool kContiguous = false;  ///< the policy's kind, read at compile time
  std::size_t s = S;                          ///< the stride, given at run time when S is 0
  /// The block stride in elements: S when known at compile time, else s.
  [[nodiscard]] constexpr std::size_t stride() const noexcept {
    if constexpr (S > 0)
      return S;
    else
      return s;
  }
};

/// The lanes' partial sums combined by the fixed pairwise tree in T, then widened to double: the
/// scalar kernels' form, for L = 8 or 4. The kernels below use simd::reduce_tree, the same tree,
/// and none calls this one now; test_simd.cpp's "the reduction tree has one fixed order on every
/// backend" checks it against the tree.
template <class T, int L>
BDSM_ALWAYS_INLINE double reduce_lanes(const T (&acc)[L]) noexcept BDSM_NONBLOCKING {
  if constexpr (L == 8) {
    return static_cast<double>(((acc[0] + acc[1]) + (acc[2] + acc[3])) +
                               ((acc[4] + acc[5]) + (acc[6] + acc[7])));
  } else {
    return static_cast<double>((acc[0] + acc[1]) + (acc[2] + acc[3]));
  }
}

namespace detail {

// -- The per-vector pieces every kernel shares --------------------------------------------------------------
// One definition each, so that free_modes, apply_modes and step_modes, in their vector loops and in
// their scalar tails, evaluate every per-mode expression identically.

/// The element of vector j (W lanes) of the chunk of L modes that starts at mode i (a multiple of
/// L), in a column addressed by a: contiguous, its first mode i + j W itself; blocked, the chunk's
/// block, (i / L) stride, plus j W.
template <int L, int W, class A>
BDSM_ALWAYS_INLINE std::size_t vector_at(const A& a, std::size_t i, int j) noexcept BDSM_NONBLOCKING {
  const auto o = static_cast<std::size_t>(j * W);
  if constexpr (A::kContiguous)
    return i + o;
  else
    return i / static_cast<std::size_t>(L) * a.stride() + o;
}

/// For the scalar tail from mode i (a multiple of L, so its modes lie in one chunk): the shift that
/// moves a column's base pointer so that mode k of the tail is at base + shift + k, as in a
/// contiguous column (0 there). The difference cannot wrap: the stride is at least L.
template <int L, class A>
BDSM_ALWAYS_INLINE std::size_t tail_shift(const A& a, std::size_t i) noexcept BDSM_NONBLOCKING {
  if constexpr (A::kContiguous)
    return 0;
  else
    return i / static_cast<std::size_t>(L) * a.stride() - i;
}

/// The free increment of W modes from the negated columns ncq = -c_q and ndk = -delta:
/// (-c_q) (q + h v) + (-delta) v, as fmadd(ncq, fmadd(h, v, q), ndk v), no result negated ("Signs"
/// above).
template <class V>
BDSM_ALWAYS_INLINE V increment(V q, V v, V ndk, V ncq, V h) noexcept BDSM_NONBLOCKING {
  return simd::fmadd(ncq, simd::fmadd(h, v, q), simd::mul(ndk, v));
}

/// sum_a w_a e_a over the P ports, from +0 in port order, one multiply-add per port: P efforts'
/// generalized force on each of W modes.
template <class V, int P>
BDSM_ALWAYS_INLINE V port_sum(const V (&w)[P], const V (&e)[P]) noexcept BDSM_NONBLOCKING {
  V u = V::zero();
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) u = simd::fmadd(w[a], e[a], u);
  return u;
}

/// diss_n vbar_n^2 of W modes added to diss, mode by mode in lane order, in double: vbar =
/// (v0 + v1) / 2 formed in double from the T values, then fmadd(dsp vbar, vbar, diss). Called
/// vector by vector in mode order, it makes the dissipation one chain over the modes in mode order,
/// as the scalar kernels summed it (a sum by lanes would reorder it).
template <class V>
BDSM_ALWAYS_INLINE double dissipation(V v0, V v1, const typename V::value_type* BDSM_RESTRICT dsp,
                                      double diss) noexcept BDSM_NONBLOCKING {
  using T = V::value_type;
  T a[V::width];
  T b[V::width];
  simd::store(a, v0);
  simd::store(b, v1);
  for (int l = 0; l < V::width; ++l) {
    const double vb = 0.5 * (static_cast<double>(a[l]) + static_cast<double>(b[l]));
    diss = fmadd(static_cast<double>(dsp[l]) * vb, vb, diss);
  }
  return diss;
}

/// Each port's J vectors of partial sums, stored to its L lanes in lane order: the scalar tail's
/// starting point.
template <class T, int P, int L, class V, int J>
BDSM_ALWAYS_INLINE void spill(const V (&acc)[P][J], T (&lanes)[P][L]) noexcept BDSM_NONBLOCKING {
  static_assert(J * V::width == L, "a chunk's vectors hold its lanes");
  for (int a = 0; a < P; ++a)
    for (int j = 0; j < J; ++j) simd::store(&lanes[a][j * V::width], acc[a][j]);
}

/// One lane's multiply-add in the scalar tail, lane = fmadd(w, d, lane), on the layer's one-lane
/// reference values (bdsm::fmadd itself).
template <class T>
BDSM_ALWAYS_INLINE void accumulate(T& lane, simd::ref<T, 1> w, simd::ref<T, 1> d) noexcept BDSM_NONBLOCKING {
  lane = simd::fmadd(w, d, simd::ref<T, 1>{{lane}}).lane[0];
}

}  // namespace detail

// ===========================================================================================================
// The string kernels: one to four ports, per sample (BDSM_NONBLOCKING)
// ===========================================================================================================

/// Bounds of the padded fused step's passes (step_modes without Tail; step_pass_vectors), the
/// measured ones: a pass takes at most kStepPassVectors vectors of a chunk and holds at most
/// kStepPassSums partial-sum vectors; in double, its partial sums and effort broadcasts together at
/// most kStepPassLiveDouble vectors.
inline constexpr int kStepPassVectors = 2;
inline constexpr int kStepPassSums = 8;
inline constexpr int kStepPassLiveDouble = 10;

/// Vectors per pass of the padded fused step with P ports in T at width W, with external efforts
/// (HasX) and efforts (HasE) or not: the largest power of two up to the chunk's L / W vectors and
/// kStepPassVectors whose 2 P partial sums each (this step's flows and the next step's free sums)
/// stay within kStepPassSums, and, in double, whose partial sums and P effort broadcasts per effort
/// kind stay within kStepPassLiveDouble. The chunk's vectors are taken in passes of this many, each
/// pass over every chunk of the run (step_modes says why). On NEON: double 2, 2, 1 and 1 for one to
/// four ports (of 4, 4, 2 and 2), but 1 for the two-port step with both effort kinds; float one
/// pass. That step's two vectors per pass had spilled a partial sum to the stack in every chunk,
/// inlined into StringLayout's runs (Apple clang 21 before the block layout, LLVM clang 23 with it:
/// docs/PROGRESS.md, P5a's question 8). Compile time. Test: "the SIMD backend is the build's
/// instruction-set level" pins the bounds, and on NEON these values.
template <class T, int P, bool HasX = false, bool HasE = false, int W = kWidthFor<T, P>>
constexpr int step_pass_vectors() noexcept {
  int jp = lanes_for<P>() / W;  // the whole chunk's vectors: one pass
  // Halve while above kStepPassVectors, or while the 2 P jp partial-sum vectors pass kStepPassSums.
  while (jp > 1 && (jp > kStepPassVectors || 2 * P * jp > kStepPassSums)) jp /= 2;
  const int broadcasts = P * ((HasX ? 1 : 0) + (HasE ? 1 : 0));  // P vectors per effort kind
  // In double, halve while the partial sums and the broadcasts pass kStepPassLiveDouble.
  while (sizeof(T) == 8 && jp > 1 && 2 * P * jp + broadcasts > kStepPassLiveDouble) jp /= 2;
  return jp;
}

/// The free pass over N modes with P ports (P <= 4; phase 2, per sample): writes each mode's free
/// increment to dv and each port's free flow sum, sum_n w_an dv_n, to out[0..P) (the overview's
/// table). With HasE the known efforts ep (P values, in T) enter each increment as y0 sum_a w_a
/// e_a; without, ep is not read. ndk and ncq: the negated columns, -delta and -c_q ("Signs"); h is
/// T/2, rounded to T. Without Tail, N must be a multiple of the lane count (a padded StringLayout
/// segment), and no scalar tail is compiled. W: lanes per vector (the backend's by default; 1 is the
/// scalar reference, for the tests). addr: the addressing of q, v, ndk, ncq, y0 and the weights (dv
/// is contiguous). Real-time safe; per vector of W modes, at least 3 + P vector operations, P + 1
/// more with HasE (the simd_guard test's minima).
template <class T, int P, bool HasE, bool Tail = true, int W = kWidthFor<T, P>, class A = Contig>
BDSM_ALWAYS_INLINE void free_modes(std::size_t N, T* BDSM_RESTRICT dv, const T* BDSM_RESTRICT q,
                                   const T* BDSM_RESTRICT v, const T* BDSM_RESTRICT ndk,
                                   const T* BDSM_RESTRICT ncq, [[maybe_unused]] const T* BDSM_RESTRICT y0,
                                   const T* const* BDSM_RESTRICT wp,
                                   [[maybe_unused]] const T* BDSM_RESTRICT ep, T h, double* BDSM_RESTRICT out,
                                   [[maybe_unused]] A addr = A{}) noexcept BDSM_NONBLOCKING {
  // 1. A chunk's L lanes are J vectors of W lanes.
  constexpr int L = lanes_for<P>();
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  // 2. The loop's constants, outside it: the weight columns, each port's effort broadcast to every
  //    lane (0 without HasE, and then never read), and h.
  const T* BDSM_RESTRICT w[P];
  V e[P];
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    e[a] = V::broadcast(HasE ? ep[a] : T(0));
  }
  const V hv = V::broadcast(h);
  // 3. One partial sum per port and lane, from +0: J vectors per port, held in registers (the loops
  //    over them are unrolled, so every index is a constant).
  V acc[P][J];
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) acc[a][j] = V::zero();
  }
  // 4. The whole chunks. Vector j of the chunk from mode i holds modes i + j W to i + j W + W - 1:
  //    k is its place in the contiguous dv, m its element in the addressed columns.
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t k = i + static_cast<std::size_t>(j * W);
      const std::size_t m = detail::vector_at<L, W>(addr, i, j);
      V wk[P];
      BDSM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + m);
      // The free increment from the negated columns, then the known efforts' term.
      V d = detail::increment(V::load(q + m), V::load(v + m), V::load(ndk + m), V::load(ncq + m), hv);
      if constexpr (HasE) d = simd::fmadd(V::load(y0 + m), detail::port_sum(wk, e), d);
      simd::store(dv + k, d);
      // Each port's lanes: lane l takes this chunk's mode i + l after the earlier chunks'.
      BDSM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) acc[a][j] = simd::fmadd(wk[a], d, acc[a][j]);
    }
  }
  // 5. The scalar tail (N % L modes; Tail only): the lanes spilled in lane order, then mode i + l
  //    onto lane l by the same per-mode functions on the one-lane reference type, then each port's
  //    tree over its L lanes, the tree reduce_tree makes. tail_shift moves the base pointers to the
  //    tail's block, where its modes lie as in a contiguous column.
  if constexpr (Tail) {
    if (i < N) {
      using S = simd::ref<T, 1>;
      T lanes[P][L];
      detail::spill(acc, lanes);
      S es[P];
      for (int a = 0; a < P; ++a) es[a] = S::broadcast(HasE ? ep[a] : T(0));
      const std::size_t sh = detail::tail_shift<L>(addr, i);
      for (int l = 0; i < N; ++i, ++l) {
        S wk[P];
        for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + sh + i);
        S d = detail::increment(S::load(q + sh + i), S::load(v + sh + i), S::load(ndk + sh + i),
                                S::load(ncq + sh + i), S::broadcast(h));
        if constexpr (HasE) d = simd::fmadd(S::load(y0 + sh + i), detail::port_sum(wk, es), d);
        simd::store(dv + i, d);
        for (int a = 0; a < P; ++a) detail::accumulate(lanes[a][l], wk[a], d);
      }
      for (int a = 0; a < P; ++a) out[a] = static_cast<double>(simd::detail::tree<T, L>(lanes[a]));
      return;
    }
  }
  // 6. No tail: each port's L lanes by the fixed tree, in T, widened to double once.
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) out[a] = static_cast<double>(simd::reduce_tree(acc[a]));
}

/// The apply over N modes with P ports (P <= 4; phase 4, per sample): with HasE adds the solved
/// efforts' term y0 sum_a w_a e_a to this step's dv (ep: P values in T; without HasE not read),
/// advances q and v by the trapezoidal step, writes each port's end flow, sum_n w_an v+_n, to
/// out[0..P), and returns the dissipation sum_n dsp_n vbar_n^2 [J] (Audit only; 0 otherwise), one
/// multiply-add per mode in mode order, in double. Reads the dv this step's free pass stored, and
/// does not write it. dv and dsp are contiguous. Without Tail, N must be a multiple of the lane
/// count. W and addr as in free_modes. Real-time safe.
template <class T, int P, bool HasE, bool Audit, bool Tail = true, int W = kWidthFor<T, P>, class A = Contig>
BDSM_ALWAYS_INLINE double apply_modes(std::size_t N, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v,
                                      const T* BDSM_RESTRICT dv, [[maybe_unused]] const T* BDSM_RESTRICT y0,
                                      [[maybe_unused]] const T* BDSM_RESTRICT dsp,
                                      const T* const* BDSM_RESTRICT wp,
                                      [[maybe_unused]] const T* BDSM_RESTRICT ep, T h,
                                      double* BDSM_RESTRICT out,
                                      [[maybe_unused]] A addr = A{}) noexcept BDSM_NONBLOCKING {
  // 1. The chunk's shape and the loop's constants, as in free_modes.
  constexpr int L = lanes_for<P>();
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* BDSM_RESTRICT w[P];
  V e[P];
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    e[a] = V::broadcast(HasE ? ep[a] : T(0));
  }
  const V hv = V::broadcast(h);
  // 2. The end flows' partial sums, one per port and lane, from +0; the dissipation, one chain.
  V acc[P][J];
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) acc[a][j] = V::zero();
  }
  double diss = 0.0;
  // 3. The whole chunks, vector by vector (k in the contiguous dv and dsp, m in the addressed
  //    columns): the solved efforts' term, the trapezoidal step, the end-flow lanes, and with Audit
  //    each mode's dissipation in mode order.
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t k = i + static_cast<std::size_t>(j * W);
      const std::size_t m = detail::vector_at<L, W>(addr, i, j);
      V wk[P];
      BDSM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + m);
      V d = V::load(dv + k);
      if constexpr (HasE) d = simd::fmadd(V::load(y0 + m), detail::port_sum(wk, e), d);
      // v+ = v + d, then q+ = q + h (v + v+), the trapezoidal rule's q+ - q = T vbar.
      const V v0 = V::load(v + m);
      const V v1 = simd::add(v0, d);
      simd::store(q + m, simd::fmadd(hv, simd::add(v0, v1), V::load(q + m)));
      simd::store(v + m, v1);
      BDSM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) acc[a][j] = simd::fmadd(wk[a], v1, acc[a][j]);
      if constexpr (Audit) diss = detail::dissipation(v0, v1, dsp + k, diss);
    }
  }
  // 4. The scalar tail (Tail only), as in free_modes: the same per-mode functions on the one-lane
  //    type, mode i + l onto lane l, the dissipation continuing its chain.
  if constexpr (Tail) {
    if (i < N) {
      using S = simd::ref<T, 1>;
      T lanes[P][L];
      detail::spill(acc, lanes);
      S es[P];
      for (int a = 0; a < P; ++a) es[a] = S::broadcast(HasE ? ep[a] : T(0));
      const S hs = S::broadcast(h);
      const std::size_t sh = detail::tail_shift<L>(addr, i);
      for (int l = 0; i < N; ++i, ++l) {
        S wk[P];
        for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + sh + i);
        S d = S::load(dv + i);
        if constexpr (HasE) d = simd::fmadd(S::load(y0 + sh + i), detail::port_sum(wk, es), d);
        const S v0 = S::load(v + sh + i);
        const S v1 = simd::add(v0, d);
        simd::store(q + sh + i, simd::fmadd(hs, simd::add(v0, v1), S::load(q + sh + i)));
        simd::store(v + sh + i, v1);
        for (int a = 0; a < P; ++a) detail::accumulate(lanes[a][l], wk[a], v1);
        if constexpr (Audit) diss = detail::dissipation(v0, v1, dsp + i, diss);
      }
      for (int a = 0; a < P; ++a) out[a] = static_cast<double>(simd::detail::tree<T, L>(lanes[a]));
      return diss;
    }
  }
  // 5. No tail: each port's tree, widened to double once.
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) out[a] = static_cast<double>(simd::reduce_tree(acc[a]));
  return diss;
}

/// The audited apply (apply_modes with Audit; phase 4 of an audited step), kept out of line:
/// ModalBank and StringLayout call this one function, so they run the same machine code. Its
/// dissipation is a double sum over the modes in order. Written as a contracted a * b + c it was an
/// llvm.fmuladd reduction, which the loop vectorizer could split (unfused) in one caller and keep
/// fused in another; as bdsm::fmadd it rounds alike in any caller, and the one copy keeps that
/// certain. On blocked columns (addr: a layout string, whose bank and runs both call this one copy
/// with the stride given at run time) it is the same arithmetic on the same lanes, so it gives the
/// contiguous copy's bits. Real-time safe.
template <class T, int P, bool HasE, class A = Contig>
BDSM_NOINLINE double apply_modes_audited(std::size_t N, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v,
                                         const T* BDSM_RESTRICT dv, const T* BDSM_RESTRICT y0,
                                         const T* BDSM_RESTRICT dsp, const T* const* BDSM_RESTRICT wp,
                                         const T* BDSM_RESTRICT ep, T h, double* BDSM_RESTRICT out,
                                         A addr = A{}) noexcept BDSM_NONBLOCKING {
  return apply_modes<T, P, HasE, true, true, kWidthFor<T, P>, A>(N, q, v, dv, y0, dsp, wp, ep, h, out, addr);
}

/// One fused pass for StringLayout's run kernels (phase 4, per sample): this step's apply, then the
/// next step's free increment and its flow sums, so that the next free pass has no mode work. Per
/// mode it evaluates the expressions of free_modes and apply_modes on the same values: the free
/// increment is recomputed from q and v (with this step's external efforts x when HasX) instead of
/// loaded from dv, which is the value free_modes stored; then the efforts e are applied as
/// apply_modes applies them. out_end[a] = sum w v+ (this step's flow_end) and out_next[a] =
/// sum w dv' with dv' = (-c_q) (q+ + h v+) + (-delta) v+, the free sums of the next step if it has
/// no external effort. Lanes and their order are free_modes' and apply_modes'. dv is not written.
/// Without Tail, N must be a multiple of the lane count L (a padded StringLayout segment), the
/// scalar tail is not compiled, and a chunk's vectors are taken in passes (step_pass_vectors); with
/// Tail (a step with a non-finite effort, on a segment's own modes) the run makes one pass. W and
/// addr as in free_modes. Real-time safe.
///
/// The fused pass reads each mode once where the two passes read it twice, and touches no dv. Three
/// ports had once measured slower fused than in two passes (13.2 against 9.8 us per 48 samples on the
/// three-port strings of milestone M2's key; M2 is the milestone of contact and the first string),
/// while clang unrolled the scalar kernels' four-lane loop and rebuilt it from two-lane pieces
/// (BDSM_LANES_AS_LOOP above; the frozen copy, tests/cpp/legacy_mode_kernels.hpp, keeps the account);
/// written with the SIMD layer, each lane loop is vectors. Four ports (a string with a hammer and a damper of
/// two points) took the two passes until a string had them; fused, the 472 strings of a piano with such
/// dampers take 42 us a sample instead of 54 (M2 Pro, 2026-12-25).
template <class T, int P, bool HasX, bool HasE, bool Tail = true, int W = kWidthFor<T, P>, class A = Contig>
BDSM_ALWAYS_INLINE void step_modes(std::size_t N, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v,
                                   const T* BDSM_RESTRICT ndk, const T* BDSM_RESTRICT ncq,
                                   [[maybe_unused]] const T* BDSM_RESTRICT y0,
                                   const T* const* BDSM_RESTRICT wp,
                                   [[maybe_unused]] const T* BDSM_RESTRICT xp,
                                   [[maybe_unused]] const T* BDSM_RESTRICT ep, T h,
                                   double* BDSM_RESTRICT out_end, double* BDSM_RESTRICT out_next,
                                   [[maybe_unused]] A addr = A{}) noexcept BDSM_NONBLOCKING {
  // 1. The chunk's shape and the loop's constants, as in free_modes, with both effort kinds'
  //    broadcasts (0 where absent, and then never read).
  constexpr int L = lanes_for<P>();
  static_assert(P <= 4, "the fused pass serves one to four ports");
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* BDSM_RESTRICT w[P];
  V x[P];
  V e[P];
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    x[a] = V::broadcast(HasX ? xp[a] : T(0));
    e[a] = V::broadcast(HasE ? ep[a] : T(0));
  }
  const V hv = V::broadcast(h);
  // 2. Passes. A padded run takes its chunks' vectors in passes of JP (step_pass_vectors), each pass
  //    over every chunk: at most two vectors and eight partial-sum vectors at once. Inlined into
  //    StringLayout's runs, larger chunks ran out of registers: in double on NEON the one-, two- and
  //    three-port steps' 4, 4 and 2 vectors (8, 16 and 12 partial-sum vectors) spilled to the stack
  //    in every effort-carrying variant, the variants of moving strings, which carry a beta effort;
  //    the two-port step with both effort kinds (strings in hammer contact) holds four effort
  //    broadcasts more and takes one vector per pass in double. The bounds are the measured ones (in
  //    float a two-port chunk's 2 vectors run best in one pass). No bit changes: a lane's sum takes
  //    the same modes in the same order in whichever pass makes it, each mode is updated once, and
  //    the tree over the L lanes is the tree over the passes' trees (the passes hold whole subtrees,
  //    in order), so every bit is the one pass's. A run with the scalar tail (the non-finite steps'
  //    own modes) makes one pass.
  constexpr int JP = Tail ? J : step_pass_vectors<T, P, HasX, HasE, W>();
  constexpr int NP = J / JP;
  // Each pass's tree of its lanes, per port: this step's end flows and the next step's free sums.
  T part_end[P][NP];
  T part_next[P][NP];
  std::size_t i = 0;
  BDSM_SIMD_UNROLL
  for (int pass = 0; pass < NP; ++pass) {
    // The pass's partial sums from +0: acc for this step's end flows, nxt for the next free sums.
    V acc[P][JP];
    V nxt[P][JP];
    BDSM_SIMD_UNROLL
    for (int a = 0; a < P; ++a) {
      BDSM_SIMD_UNROLL
      for (int j = 0; j < JP; ++j) acc[a][j] = nxt[a][j] = V::zero();
    }
    // 3. Every chunk, the pass's vectors of it: vector (pass JP + j) of the chunk, at element k of
    //    the addressed columns (the fused step reads no contiguous column).
    for (i = 0; i + L <= N; i += L) {
      BDSM_SIMD_UNROLL
      for (int j = 0; j < JP; ++j) {
        const std::size_t k = detail::vector_at<L, W>(addr, i, pass * JP + j);
        V wk[P];
        BDSM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + k);
        const V q0 = V::load(q + k);
        const V v0 = V::load(v + k);
        const V ndkk = V::load(ndk + k);
        const V ncqk = V::load(ncq + k);
        // This step's increment, recomputed as the free pass would have stored it: the free
        // increment, the known efforts' term, then the solved efforts' (apply_modes' order).
        V d = detail::increment(q0, v0, ndkk, ncqk, hv);
        if constexpr (HasX || HasE) {
          const V y = V::load(y0 + k);
          if constexpr (HasX) d = simd::fmadd(y, detail::port_sum(wk, x), d);
          if constexpr (HasE) d = simd::fmadd(y, detail::port_sum(wk, e), d);
        }
        // The trapezoidal step, as apply_modes takes it.
        const V v1 = simd::add(v0, d);
        const V q1 = simd::fmadd(hv, simd::add(v0, v1), q0);
        simd::store(q + k, q1);
        simd::store(v + k, v1);
        // This step's end-flow lanes; then the next step's free increment from the new state (no
        // external effort) and its lanes.
        BDSM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) acc[a][j] = simd::fmadd(wk[a], v1, acc[a][j]);
        const V d1 = detail::increment(q1, v1, ndkk, ncqk, hv);
        BDSM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) nxt[a][j] = simd::fmadd(wk[a], d1, nxt[a][j]);
      }
    }
    // 4. The scalar tail (Tail only, in the one pass): as free_modes' and apply_modes' tails, both
    //    sums continuing their lanes, then both trees.
    if constexpr (Tail) {
      static_assert(NP == 1, "a run with the scalar tail makes one pass");
      if (i < N) {
        using S = simd::ref<T, 1>;
        T lanes_end[P][L];
        T lanes_next[P][L];
        detail::spill(acc, lanes_end);
        detail::spill(nxt, lanes_next);
        S xs[P];
        S es[P];
        for (int a = 0; a < P; ++a) {
          xs[a] = S::broadcast(HasX ? xp[a] : T(0));
          es[a] = S::broadcast(HasE ? ep[a] : T(0));
        }
        const S hs = S::broadcast(h);
        const std::size_t sh = detail::tail_shift<L>(addr, i);
        for (int l = 0; i < N; ++i, ++l) {
          S wk[P];
          for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + sh + i);
          const S q0 = S::load(q + sh + i);
          const S v0 = S::load(v + sh + i);
          const S ndkk = S::load(ndk + sh + i);
          const S ncqk = S::load(ncq + sh + i);
          S d = detail::increment(q0, v0, ndkk, ncqk, hs);
          if constexpr (HasX) d = simd::fmadd(S::load(y0 + sh + i), detail::port_sum(wk, xs), d);
          if constexpr (HasE) d = simd::fmadd(S::load(y0 + sh + i), detail::port_sum(wk, es), d);
          const S v1 = simd::add(v0, d);
          const S q1 = simd::fmadd(hs, simd::add(v0, v1), q0);
          simd::store(q + sh + i, q1);
          simd::store(v + sh + i, v1);
          for (int a = 0; a < P; ++a) detail::accumulate(lanes_end[a][l], wk[a], v1);
          const S d1 = detail::increment(q1, v1, ndkk, ncqk, hs);
          for (int a = 0; a < P; ++a) detail::accumulate(lanes_next[a][l], wk[a], d1);
        }
        for (int a = 0; a < P; ++a) {
          out_end[a] = static_cast<double>(simd::detail::tree<T, L>(lanes_end[a]));
          out_next[a] = static_cast<double>(simd::detail::tree<T, L>(lanes_next[a]));
        }
        return;
      }
    }
    // 5. This pass's tree per port, over its JP vectors' lanes: one whole subtree of the L lanes'.
    BDSM_SIMD_UNROLL
    for (int a = 0; a < P; ++a) {
      part_end[a][pass] = simd::reduce_tree(acc[a]);
      part_next[a][pass] = simd::reduce_tree(nxt[a]);
    }
  }
  // 6. The passes' trees by the tree over NP, in pass order: the tree over the L lanes, widened to
  //    double once.
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    out_end[a] = static_cast<double>(simd::detail::tree<T, NP>(part_end[a]));
    out_next[a] = static_cast<double>(simd::detail::tree<T, NP>(part_next[a]));
  }
}

// ===========================================================================================================
// The range form: one string's pass split into mode-range and port-range units (BDSM_NONBLOCKING)
// ===========================================================================================================
// The overview's "The range form" says what each unit does and why its results are the whole kernel's
// bits. Each mode-range function is its whole kernel's per-mode loop over [m0, m1) with no sum; each
// port-range function is its whole kernel's lane sums for the ports [a0, a1) over every slot, reading
// what the mode-range units stored. Shared preconditions: m0 <= m1; a range that is not empty starts
// at a multiple of L = lanes_for<P>(), and so does its end without Tail; with Tail, m1 may end in a
// partial chunk (the last range of a bank's own modes, ending at its n); an empty range
// (m0 = m1, anywhere) does nothing. 0 <= a0 <= a1 <= P; an empty port range does nothing
// (test_mode_ranges.cpp runs both kinds). The columns, h, W and addr are the whole kernels'. A unit
// writes nothing outside its range: a mode-range unit only the slots [m0, m1) of the columns it
// updates, a port-range unit only out[a] (and out_next[a]) for a in [a0, a1).

namespace detail {

// -- The port-range sums, K ports at a time -----------------------------------------------------------------
// One instantiation per count K of ports in the range, so that a range's ports share each load of
// the summed column and keep their partial sums in registers; the public port-range functions
// below choose K from a1 - a0 at run time.

/// The flow sums of the K ports [a0, a0 + K) of a P-port string over its N slots: out[a] = sum_n
/// w_an x_n, each as the whole kernels form a port's sum (the overview's "Lanes"): L partial sums in
/// T from +0, lane l taking the slots l, l + L, l + 2L, ... in order with one multiply-add
/// fmadd(w, x, lane) each, a scalar tail (Tail; N % L slots) putting slot chunk_end + l on lane l,
/// and the lanes combined by the fixed tree in T, widened to double once. x is contiguous (x_n at
/// x[n]: the free pass's dv) or, with XAddressed, a column addressed by addr (x_n at the slot's
/// element: the apply's v+), as the weights always are. Writes out[a0 .. a0 + K) only. Real-time
/// safe; per vector of W slots, at least K vector operations (the simd_guard test's minima).
template <class T, int P, int K, bool XAddressed, bool Tail, int W, class A>
BDSM_ALWAYS_INLINE void port_sums(std::size_t N, int a0, const T* BDSM_RESTRICT x,
                                  const T* const* BDSM_RESTRICT wp, double* BDSM_RESTRICT out,
                                  [[maybe_unused]] A addr) noexcept BDSM_NONBLOCKING {
  // 1. The string's chunk (its P ports' L, whatever K is) in J vectors of W lanes, and the range's
  //    weight columns.
  constexpr int L = lanes_for<P>();
  static_assert(P >= 1 && P <= 4 && K >= 1 && K <= P, "one to P ports of a one- to four-port string");
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* BDSM_RESTRICT w[K];
  BDSM_SIMD_UNROLL
  for (int b = 0; b < K; ++b) w[b] = wp[a0 + b];
  // 2. One partial sum per port and lane, from +0, as in the whole kernels.
  V acc[K][J];
  BDSM_SIMD_UNROLL
  for (int b = 0; b < K; ++b) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) acc[b][j] = V::zero();
  }
  // 3. Every whole chunk, the padding's included: vector j of the chunk from slot i holds the slots
  //    i + j W to i + j W + W - 1 on the whole kernel's lanes; x is loaded once for the K ports. The
  //    operands are in the whole kernels' order, fmadd(w, x, lane).
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t m = detail::vector_at<L, W>(addr, i, j);
      const std::size_t xi = XAddressed ? m : i + static_cast<std::size_t>(j * W);
      const V xk = V::load(x + xi);
      BDSM_SIMD_UNROLL
      for (int b = 0; b < K; ++b) acc[b][j] = simd::fmadd(V::load(w[b] + m), xk, acc[b][j]);
    }
  }
  // 4. The scalar tail (Tail only): the lanes spilled in lane order, then the tail's slot
  //    chunk_end + l onto lane l on the one-lane reference type, at base pointers moved to the tail's
  //    block, then each port's tree over its L lanes (the whole kernels' tail).
  if constexpr (Tail) {
    if (i < N) {
      using S = simd::ref<T, 1>;
      T lanes[K][L];
      detail::spill(acc, lanes);
      const std::size_t sh = detail::tail_shift<L>(addr, i);
      for (int l = 0; i < N; ++i, ++l) {
        const S xs = S::load(x + (XAddressed ? sh + i : i));
        for (int b = 0; b < K; ++b) detail::accumulate(lanes[b][l], S::load(w[b] + sh + i), xs);
      }
      for (int b = 0; b < K; ++b) out[a0 + b] = static_cast<double>(simd::detail::tree<T, L>(lanes[b]));
      return;
    }
  }
  // 5. No tail: each port's tree over its J vectors' lanes, in T, widened to double once.
  BDSM_SIMD_UNROLL
  for (int b = 0; b < K; ++b) out[a0 + b] = static_cast<double>(simd::reduce_tree(acc[b]));
}

/// The fused apply's flow sums of the K ports [a0, a0 + K) of a P-port string (P <= 4) over its N
/// slots, from the q+ and v+ that the fused apply's mode-range units stored: out_end[a] = sum_n
/// w_an v+_n, this step's end flows, and out_next[a] = sum_n w_an dv'_n, the next step's free sums,
/// with dv' = increment(q+, v+) recomputed per slot from the stored values: the expression
/// step_modes forms in its registers from the same values, so the same bits. Each sum's lanes, order
/// and tree are port_sums' (step_modes' passes make the same tree: the overview's "The range form").
/// Writes out_end[a0 .. a0 + K) and out_next[a0 .. a0 + K) only. Real-time safe; per vector of W
/// slots, at least 3 + 2 K vector operations (the increment, and a multiply-add per sum).
template <class T, int P, int K, bool Tail, int W, class A>
BDSM_ALWAYS_INLINE void step_port_sums(std::size_t N, int a0, const T* BDSM_RESTRICT q,
                                       const T* BDSM_RESTRICT v, const T* BDSM_RESTRICT ndk,
                                       const T* BDSM_RESTRICT ncq, const T* const* BDSM_RESTRICT wp, T h,
                                       double* BDSM_RESTRICT out_end, double* BDSM_RESTRICT out_next,
                                       [[maybe_unused]] A addr) noexcept BDSM_NONBLOCKING {
  // 1. The chunk's shape, the range's weight columns and h, as in port_sums.
  constexpr int L = lanes_for<P>();
  static_assert(P >= 1 && P <= 4 && K >= 1 && K <= P, "one to P ports of a one- to four-port string");
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* BDSM_RESTRICT w[K];
  BDSM_SIMD_UNROLL
  for (int b = 0; b < K; ++b) w[b] = wp[a0 + b];
  const V hv = V::broadcast(h);
  // 2. The partial sums from +0: acc for the end flows, nxt for the next free sums.
  V acc[K][J];
  V nxt[K][J];
  BDSM_SIMD_UNROLL
  for (int b = 0; b < K; ++b) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) acc[b][j] = nxt[b][j] = V::zero();
  }
  // 3. Every whole chunk: the stored q+ and v+, this step's end-flow lanes, then the next free
  //    increment from them and its lanes, in step_modes' order and with its operands.
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t m = detail::vector_at<L, W>(addr, i, j);
      V wk[K];
      BDSM_SIMD_UNROLL
      for (int b = 0; b < K; ++b) wk[b] = V::load(w[b] + m);
      const V q1 = V::load(q + m);
      const V v1 = V::load(v + m);
      BDSM_SIMD_UNROLL
      for (int b = 0; b < K; ++b) acc[b][j] = simd::fmadd(wk[b], v1, acc[b][j]);
      const V d1 = detail::increment(q1, v1, V::load(ndk + m), V::load(ncq + m), hv);
      BDSM_SIMD_UNROLL
      for (int b = 0; b < K; ++b) nxt[b][j] = simd::fmadd(wk[b], d1, nxt[b][j]);
    }
  }
  // 4. The scalar tail (Tail only), as port_sums' tail, both sums continuing their lanes.
  if constexpr (Tail) {
    if (i < N) {
      using S = simd::ref<T, 1>;
      T lanes_end[K][L];
      T lanes_next[K][L];
      detail::spill(acc, lanes_end);
      detail::spill(nxt, lanes_next);
      const S hs = S::broadcast(h);
      const std::size_t sh = detail::tail_shift<L>(addr, i);
      for (int l = 0; i < N; ++i, ++l) {
        S wk[K];
        for (int b = 0; b < K; ++b) wk[b] = S::load(w[b] + sh + i);
        const S q1 = S::load(q + sh + i);
        const S v1 = S::load(v + sh + i);
        for (int b = 0; b < K; ++b) detail::accumulate(lanes_end[b][l], wk[b], v1);
        const S d1 = detail::increment(q1, v1, S::load(ndk + sh + i), S::load(ncq + sh + i), hs);
        for (int b = 0; b < K; ++b) detail::accumulate(lanes_next[b][l], wk[b], d1);
      }
      for (int b = 0; b < K; ++b) {
        out_end[a0 + b] = static_cast<double>(simd::detail::tree<T, L>(lanes_end[b]));
        out_next[a0 + b] = static_cast<double>(simd::detail::tree<T, L>(lanes_next[b]));
      }
      return;
    }
  }
  // 5. No tail: each port's two trees, widened to double once.
  BDSM_SIMD_UNROLL
  for (int b = 0; b < K; ++b) {
    out_end[a0 + b] = static_cast<double>(simd::reduce_tree(acc[b]));
    out_next[a0 + b] = static_cast<double>(simd::reduce_tree(nxt[b]));
  }
}

}  // namespace detail

// -- Mode-range units: a pass's per-mode work over slots [m0, m1), no sum -----------------------------------

/// The free pass's per-mode work over the slots [m0, m1) of a P-port string (P <= 4; phase 2, per
/// sample): each slot's free increment, written to dv, with the known efforts' term when HasE:
/// free_modes' expressions on the same values, so its dv bits. No flow sum: free_port_range sums dv
/// once every mode range is done. dv is stored for every slot of the range, a padded segment's
/// inert slots included. ep (P values in T) and wp are read with HasE only; the rest as in
/// free_modes, and the bounds as the section above says. Real-time safe; per vector of W slots, at
/// least 3 vector operations, P + 1 more with HasE (the simd_guard test's minima).
template <class T, int P, bool HasE, bool Tail = true, int W = kWidthFor<T, P>, class A = Contig>
BDSM_ALWAYS_INLINE void free_mode_range(std::size_t m0, std::size_t m1, T* BDSM_RESTRICT dv,
                                        const T* BDSM_RESTRICT q, const T* BDSM_RESTRICT v,
                                        const T* BDSM_RESTRICT ndk, const T* BDSM_RESTRICT ncq,
                                        [[maybe_unused]] const T* BDSM_RESTRICT y0,
                                        [[maybe_unused]] const T* const* BDSM_RESTRICT wp,
                                        [[maybe_unused]] const T* BDSM_RESTRICT ep, T h,
                                        [[maybe_unused]] A addr = A{}) noexcept BDSM_NONBLOCKING {
  // 1. A chunk's L lanes are J vectors of W lanes; the loop's constants as in free_modes (the weight
  //    columns and the efforts' broadcasts only with HasE).
  constexpr int L = lanes_for<P>();
  static_assert(P >= 1 && P <= 4, "the string kernels take one to four ports");
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* BDSM_RESTRICT w[P];
  V e[P];
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    w[a] = HasE ? wp[a] : nullptr;
    e[a] = V::broadcast(HasE ? ep[a] : T(0));
  }
  const V hv = V::broadcast(h);
  // 2. The range's whole chunks from m0 (k in the contiguous dv, m in the addressed columns): the
  //    free increment from the negated columns, then the known efforts' term, port_sum over all P
  //    ports from +0, as free_modes adds it.
  std::size_t i = m0;
  for (; i + L <= m1; i += L) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t k = i + static_cast<std::size_t>(j * W);
      const std::size_t m = detail::vector_at<L, W>(addr, i, j);
      V d = detail::increment(V::load(q + m), V::load(v + m), V::load(ndk + m), V::load(ncq + m), hv);
      if constexpr (HasE) {
        V wk[P];
        BDSM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + m);
        d = simd::fmadd(V::load(y0 + m), detail::port_sum(wk, e), d);
      }
      simd::store(dv + k, d);
    }
  }
  // 3. The scalar tail (Tail only): the range's last slots, fewer than L, by the same functions on
  //    the one-lane type, at base pointers moved to their block.
  if constexpr (Tail) {
    if (i < m1) {
      using S = simd::ref<T, 1>;
      S es[P];
      for (int a = 0; a < P; ++a) es[a] = S::broadcast(HasE ? ep[a] : T(0));
      const S hs = S::broadcast(h);
      const std::size_t sh = detail::tail_shift<L>(addr, i);
      for (; i < m1; ++i) {
        S d = detail::increment(S::load(q + sh + i), S::load(v + sh + i), S::load(ndk + sh + i),
                                S::load(ncq + sh + i), hs);
        if constexpr (HasE) {
          S wk[P];
          for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + sh + i);
          d = simd::fmadd(S::load(y0 + sh + i), detail::port_sum(wk, es), d);
        }
        simd::store(dv + i, d);
      }
    }
  }
}

/// The two-pass apply's per-mode work over the slots [m0, m1) of a P-port string (P <= 4; phase 4,
/// per sample: a four-port layout segment, or a bank's own modes): with HasE the solved efforts'
/// term y0 sum_a w_a e_a added to the dv this step's free pass stored, then the trapezoidal step,
/// v+ = v + d and q+ = fmadd(h, v + v+, q), q+ and v+ stored: apply_modes' expressions on the same
/// values, so its bits. No end-flow sum (apply_port_range sums v+ once every mode range is done) and
/// no dissipation: an audited apply runs whole (apply_modes_audited), its dissipation one chain in
/// mode order. Reads dv and does not write it. ep and wp are read with HasE only; the rest as in
/// apply_modes, the bounds as the section above says. Real-time safe; per vector of W slots, at
/// least 3 vector operations, P + 1 more with HasE.
template <class T, int P, bool HasE, bool Tail = true, int W = kWidthFor<T, P>, class A = Contig>
BDSM_ALWAYS_INLINE void apply_mode_range(std::size_t m0, std::size_t m1, T* BDSM_RESTRICT q,
                                         T* BDSM_RESTRICT v, const T* BDSM_RESTRICT dv,
                                         [[maybe_unused]] const T* BDSM_RESTRICT y0,
                                         [[maybe_unused]] const T* const* BDSM_RESTRICT wp,
                                         [[maybe_unused]] const T* BDSM_RESTRICT ep, T h,
                                         [[maybe_unused]] A addr = A{}) noexcept BDSM_NONBLOCKING {
  // 1. The chunk's shape and the loop's constants, as in free_mode_range.
  constexpr int L = lanes_for<P>();
  static_assert(P >= 1 && P <= 4, "the string kernels take one to four ports");
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* BDSM_RESTRICT w[P];
  V e[P];
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    w[a] = HasE ? wp[a] : nullptr;
    e[a] = V::broadcast(HasE ? ep[a] : T(0));
  }
  const V hv = V::broadcast(h);
  // 2. The range's whole chunks: the solved efforts' term, then the trapezoidal step, in
  //    apply_modes' order.
  std::size_t i = m0;
  for (; i + L <= m1; i += L) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t k = i + static_cast<std::size_t>(j * W);
      const std::size_t m = detail::vector_at<L, W>(addr, i, j);
      V d = V::load(dv + k);
      if constexpr (HasE) {
        V wk[P];
        BDSM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + m);
        d = simd::fmadd(V::load(y0 + m), detail::port_sum(wk, e), d);
      }
      const V v0 = V::load(v + m);
      const V v1 = simd::add(v0, d);
      simd::store(q + m, simd::fmadd(hv, simd::add(v0, v1), V::load(q + m)));
      simd::store(v + m, v1);
    }
  }
  // 3. The scalar tail (Tail only), as in free_mode_range.
  if constexpr (Tail) {
    if (i < m1) {
      using S = simd::ref<T, 1>;
      S es[P];
      for (int a = 0; a < P; ++a) es[a] = S::broadcast(HasE ? ep[a] : T(0));
      const S hs = S::broadcast(h);
      const std::size_t sh = detail::tail_shift<L>(addr, i);
      for (; i < m1; ++i) {
        S d = S::load(dv + i);
        if constexpr (HasE) {
          S wk[P];
          for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + sh + i);
          d = simd::fmadd(S::load(y0 + sh + i), detail::port_sum(wk, es), d);
        }
        const S v0 = S::load(v + sh + i);
        const S v1 = simd::add(v0, d);
        simd::store(q + sh + i, simd::fmadd(hs, simd::add(v0, v1), S::load(q + sh + i)));
        simd::store(v + sh + i, v1);
      }
    }
  }
}

/// The fused apply's per-mode work over the slots [m0, m1) of a P-port string (P <= 4; phase 4, per
/// sample: a one- to three-port layout segment): this step's increment recomputed from q and v as
/// step_modes recomputes it, the known efforts' term with HasX and then the solved efforts' with
/// HasE, then the trapezoidal step, q+ and v+ stored: step_modes' expressions on the same values, so
/// its bits. No sum (step_port_range forms the end flows and the next free sums from the stored q+
/// and v+). Reads and writes no dv, as step_modes writes none: after a precomputed free pass dv is
/// stale, and this function cannot read it. xp, ep and wp are read with HasX or HasE only; the rest
/// as in step_modes, the bounds as the section above says. Real-time safe; per vector of W slots, at
/// least 6 vector operations, P + 1 more for each effort kind.
template <class T, int P, bool HasX, bool HasE, bool Tail = true, int W = kWidthFor<T, P>, class A = Contig>
BDSM_ALWAYS_INLINE void step_mode_range(std::size_t m0, std::size_t m1, T* BDSM_RESTRICT q,
                                        T* BDSM_RESTRICT v, const T* BDSM_RESTRICT ndk,
                                        const T* BDSM_RESTRICT ncq,
                                        [[maybe_unused]] const T* BDSM_RESTRICT y0,
                                        [[maybe_unused]] const T* const* BDSM_RESTRICT wp,
                                        [[maybe_unused]] const T* BDSM_RESTRICT xp,
                                        [[maybe_unused]] const T* BDSM_RESTRICT ep, T h,
                                        [[maybe_unused]] A addr = A{}) noexcept BDSM_NONBLOCKING {
  // 1. The chunk's shape and the loop's constants, with both effort kinds' broadcasts (+0 where
  //    absent, and then never read).
  constexpr int L = lanes_for<P>();
  static_assert(P >= 1 && P <= 4, "the fused pass serves one to four ports");
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* BDSM_RESTRICT w[P];
  V x[P];
  V e[P];
  BDSM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    w[a] = (HasX || HasE) ? wp[a] : nullptr;
    x[a] = V::broadcast(HasX ? xp[a] : T(0));
    e[a] = V::broadcast(HasE ? ep[a] : T(0));
  }
  const V hv = V::broadcast(h);
  // 2. The range's whole chunks: the free increment from q and v, the known efforts' term, the
  //    solved efforts', then the trapezoidal step, in step_modes' order (the fused step reads no
  //    contiguous column).
  std::size_t i = m0;
  for (; i + L <= m1; i += L) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t m = detail::vector_at<L, W>(addr, i, j);
      const V q0 = V::load(q + m);
      const V v0 = V::load(v + m);
      V d = detail::increment(q0, v0, V::load(ndk + m), V::load(ncq + m), hv);
      if constexpr (HasX || HasE) {
        V wk[P];
        BDSM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + m);
        const V y = V::load(y0 + m);
        if constexpr (HasX) d = simd::fmadd(y, detail::port_sum(wk, x), d);
        if constexpr (HasE) d = simd::fmadd(y, detail::port_sum(wk, e), d);
      }
      const V v1 = simd::add(v0, d);
      simd::store(q + m, simd::fmadd(hv, simd::add(v0, v1), q0));
      simd::store(v + m, v1);
    }
  }
  // 3. The scalar tail (Tail only), as in free_mode_range.
  if constexpr (Tail) {
    if (i < m1) {
      using S = simd::ref<T, 1>;
      S xs[P];
      S es[P];
      for (int a = 0; a < P; ++a) {
        xs[a] = S::broadcast(HasX ? xp[a] : T(0));
        es[a] = S::broadcast(HasE ? ep[a] : T(0));
      }
      const S hs = S::broadcast(h);
      const std::size_t sh = detail::tail_shift<L>(addr, i);
      for (; i < m1; ++i) {
        const S q0 = S::load(q + sh + i);
        const S v0 = S::load(v + sh + i);
        S d = detail::increment(q0, v0, S::load(ndk + sh + i), S::load(ncq + sh + i), hs);
        if constexpr (HasX || HasE) {
          S wk[P];
          for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + sh + i);
          if constexpr (HasX) d = simd::fmadd(S::load(y0 + sh + i), detail::port_sum(wk, xs), d);
          if constexpr (HasE) d = simd::fmadd(S::load(y0 + sh + i), detail::port_sum(wk, es), d);
        }
        const S v1 = simd::add(v0, d);
        simd::store(q + sh + i, simd::fmadd(hs, simd::add(v0, v1), q0));
        simd::store(v + sh + i, v1);
      }
    }
  }
}

// -- Port-range units: some ports' flow sums over every slot, each port whole -------------------------------

/// The free pass's flow sums of the ports [a0, a1) of a P-port string (P <= 4; phase 2, per sample),
/// each port whole: out[a] = sum_n w_an dv_n over the N slots, for a0 <= a < a1, as free_modes forms
/// out[a] (the same lanes, order and tree), from the dv that the free pass's mode-range units stored
/// over every slot of [0, N). N is every slot: a padded segment's padded length (without Tail, a
/// multiple of L), its inert slots summed as free_modes sums them, or a bank's own n with Tail. dv is
/// contiguous, the weights addressed by addr. Writes out[a0 .. a1) only (a1 - a0 outside [1, P]:
/// nothing). Real-time safe; per vector of W slots, at least a1 - a0 vector operations.
template <class T, int P, bool Tail = true, int W = kWidthFor<T, P>, class A = Contig>
BDSM_ALWAYS_INLINE void free_port_range(std::size_t N, int a0, int a1, const T* BDSM_RESTRICT dv,
                                        const T* const* BDSM_RESTRICT wp, double* BDSM_RESTRICT out,
                                        A addr = A{}) noexcept BDSM_NONBLOCKING {
  // The count of ports, a run-time value, picks the instantiation that keeps their sums in registers.
  switch (a1 - a0) {
    case 1:
      detail::port_sums<T, P, 1, false, Tail, W>(N, a0, dv, wp, out, addr);
      break;
    case 2:
      if constexpr (P >= 2) detail::port_sums<T, P, 2, false, Tail, W>(N, a0, dv, wp, out, addr);
      break;
    case 3:
      if constexpr (P >= 3) detail::port_sums<T, P, 3, false, Tail, W>(N, a0, dv, wp, out, addr);
      break;
    case 4:
      if constexpr (P >= 4) detail::port_sums<T, P, 4, false, Tail, W>(N, a0, dv, wp, out, addr);
      break;
    default:
      break;
  }
}

/// The two-pass apply's end flows of the ports [a0, a1) of a P-port string (P <= 4; phase 4, per
/// sample), each port whole: out[a] = sum_n w_an v+_n over the N slots, for a0 <= a < a1, as
/// apply_modes forms out[a], from the v+ that the apply's mode-range units stored. v and the weights
/// are addressed by addr; N, Tail and the writes as in free_port_range. Real-time safe; per vector
/// of W slots, at least a1 - a0 vector operations.
template <class T, int P, bool Tail = true, int W = kWidthFor<T, P>, class A = Contig>
BDSM_ALWAYS_INLINE void apply_port_range(std::size_t N, int a0, int a1, const T* BDSM_RESTRICT v,
                                         const T* const* BDSM_RESTRICT wp, double* BDSM_RESTRICT out,
                                         A addr = A{}) noexcept BDSM_NONBLOCKING {
  // As in free_port_range, with v addressed as the weights are.
  switch (a1 - a0) {
    case 1:
      detail::port_sums<T, P, 1, true, Tail, W>(N, a0, v, wp, out, addr);
      break;
    case 2:
      if constexpr (P >= 2) detail::port_sums<T, P, 2, true, Tail, W>(N, a0, v, wp, out, addr);
      break;
    case 3:
      if constexpr (P >= 3) detail::port_sums<T, P, 3, true, Tail, W>(N, a0, v, wp, out, addr);
      break;
    case 4:
      if constexpr (P >= 4) detail::port_sums<T, P, 4, true, Tail, W>(N, a0, v, wp, out, addr);
      break;
    default:
      break;
  }
}

/// The fused apply's sums of the ports [a0, a1) of a P-port string (P <= 4; phase 4, per sample),
/// each port whole, from the q+ and v+ that the fused apply's mode-range units stored: out_end[a] =
/// sum_n w_an v+_n, this step's end flow, and out_next[a] = sum_n w_an dv'_n, the next step's free
/// sum with dv' = (-c_q) (q+ + h v+) + (-delta) v+ recomputed per slot (detail::step_port_sums), for
/// a0 <= a < a1: step_modes' out_end[a] and out_next[a], bit for bit, whatever its passes. N is every
/// slot (a padded segment's padded length, its inert slots summed, or a bank's own n with Tail);
/// every column addressed by addr. Writes out_end and out_next at [a0, a1) only. Real-time safe; per
/// vector of W slots, at least 3 + 2 (a1 - a0) vector operations.
template <class T, int P, bool Tail = true, int W = kWidthFor<T, P>, class A = Contig>
BDSM_ALWAYS_INLINE void step_port_range(std::size_t N, int a0, int a1, const T* BDSM_RESTRICT q,
                                        const T* BDSM_RESTRICT v, const T* BDSM_RESTRICT ndk,
                                        const T* BDSM_RESTRICT ncq, const T* const* BDSM_RESTRICT wp, T h,
                                        double* BDSM_RESTRICT out_end, double* BDSM_RESTRICT out_next,
                                        A addr = A{}) noexcept BDSM_NONBLOCKING {
  // As in free_port_range: the run-time count picks the instantiation.
  switch (a1 - a0) {
    case 1:
      detail::step_port_sums<T, P, 1, Tail, W>(N, a0, q, v, ndk, ncq, wp, h, out_end, out_next, addr);
      break;
    case 2:
      if constexpr (P >= 2)
        detail::step_port_sums<T, P, 2, Tail, W>(N, a0, q, v, ndk, ncq, wp, h, out_end, out_next, addr);
      break;
    case 3:
      if constexpr (P >= 3)
        detail::step_port_sums<T, P, 3, Tail, W>(N, a0, q, v, ndk, ncq, wp, h, out_end, out_next, addr);
      break;
    case 4:
      if constexpr (P >= 4)
        detail::step_port_sums<T, P, 4, Tail, W>(N, a0, q, v, ndk, ncq, wp, h, out_end, out_next, addr);
      break;
    default:
      break;
  }
}

// ===========================================================================================================
// The dot blocks: a board's flow sums (ModalBank's generic path, more than four ports)
// ===========================================================================================================

/// Lanes per port of the dot blocks (dot_block): four, as ModalBank's generic path has summed them.
inline constexpr int kDotLanes = 4;
/// Ports per dot block in ModalBank's generic path (ADR-0003 6.3: eight, from four).
inline constexpr int kDotBlockPorts = 8;

/// The flow sums of B ports over N modes, for ModalBank's generic path (more than four ports: a
/// board; phases 2 and 4, per sample): out[b] = sum_n w_b[n] x[n] (x the free increments dv or the
/// velocities v+), on contiguous columns. Each port's sum is its own, whatever the ports beside it:
/// four lanes (kDotLanes), lane l accumulating the modes l, l + 4, l + 8, ... in order with a
/// multiply-add each, a run's last N % 4 modes on lanes 0, 1, ... in a scalar tail, and the lanes
/// combined as ((a0 + a1) + (a2 + a3)) in T, widened to double: the sums the scalar blocks of four
/// ports made before, in the same order, so a block of any size gives every port the same bits
/// (test_simd.cpp's "the board's dot blocks equal the four-port blocks they replaced, bit for bit"
/// checks them against a frozen copy of those blocks). A port's four lanes are J = 4 / W vectors of
/// W lanes, W = simd::chunk_width<T, 4>() (NEON: two doubles or four floats); B ports hold B J
/// partial-sum vectors (eight ports in double on NEON: sixteen, which stay in its 32 registers; at
/// x86-64's SSE2 floor, with 16 registers in all, three of them pass through the stack each chunk,
/// docs/PROGRESS.md, P5b's question 10), and each chunk loads x once for all B ports. Written with
/// the layer because the compiler's vectorizer had turned the scalar eight-port block scalar
/// (ADR-0003 6.2: 3x slower); the simd_guard test counts its vectors. W: lanes per vector (the
/// backend's by default; 1 is the scalar reference, for the tests). Real-time safe.
template <class T, int B, int W = simd::chunk_width<T, kDotLanes>()>
BDSM_ALWAYS_INLINE void dot_block(std::size_t N, const T* const* BDSM_RESTRICT wp, const T* BDSM_RESTRICT x,
                                  double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
  // 1. A port's four lanes in J vectors of W lanes; B ports, B J partial-sum vectors from +0.
  constexpr int L = kDotLanes;
  static_assert(B >= 1 && B <= kDotBlockPorts, "a dot block holds one to eight ports");
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* BDSM_RESTRICT w[B];
  BDSM_SIMD_UNROLL
  for (int b = 0; b < B; ++b) w[b] = wp[b];
  V acc[B][J];
  BDSM_SIMD_UNROLL
  for (int b = 0; b < B; ++b) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) acc[b][j] = V::zero();
  }
  // 2. Whole chunks of four modes: each chunk's x loaded once for all B ports; lane l of every port
  //    takes the modes l, l + 4, ... in order.
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t k = i + static_cast<std::size_t>(j * W);
      const V xk = V::load(x + k);
      BDSM_SIMD_UNROLL
      for (int b = 0; b < B; ++b) acc[b][j] = simd::fmadd(V::load(w[b] + k), xk, acc[b][j]);
    }
  }
  // 3. The tail (N % 4 modes) on lanes 0, 1, ... in scalar code, then each port's tree.
  if (i < N) {
    using S = simd::ref<T, 1>;
    T lanes[B][L];
    detail::spill(acc, lanes);
    for (int l = 0; i < N; ++i, ++l)
      for (int b = 0; b < B; ++b) detail::accumulate(lanes[b][l], S::load(w[b] + i), S::load(x + i));
    for (int b = 0; b < B; ++b) out[b] = static_cast<double>(simd::detail::tree<T, L>(lanes[b]));
    return;
  }
  // 4. No tail: each port's tree, ((a0 + a1) + (a2 + a3)), widened to double once.
  BDSM_SIMD_UNROLL
  for (int b = 0; b < B; ++b) out[b] = static_cast<double>(simd::reduce_tree(acc[b]));
}

}  // namespace bdsm::kernels
