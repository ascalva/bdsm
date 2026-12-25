// The SIMD guard (ADR-0003 6.2: "a benchmark or an instruction-count check guards every one"):
// every string kernel the audio path runs, on contiguous columns and on StringLayout's blocks
// (ADR-0003 6.3), the same kernels' range form (mode_kernels.hpp, "The range form": mode-range and
// port-range units, for a string whose step several threads share), the dot blocks of ModalBank's
// generic path (a board's flow sums, one to eight ports: kernels::dot_block), and the A6 idle
// commit's passes (bdsm/junctions/substep_idle.hpp: fused_idle, lifted_idle; A6 is the step that
// built the sub-stepped keys) and the one a quiet key takes in their place
// (bdsm/junctions/substep_quiet.hpp: quiet_idle), compiled as the build compiles the core (the same flags,
// one instruction-set level), out of line under a fixed name, so that check_simd_guard.py can count its
// instructions in this executable's object code. Run, the executable prints one line per kernel:
// its symbol, the least number of vector floating-point instructions its main loops hold (one
// chunk: J = L / W vectors, each with the per-vector operations counted below; the padded fused
// step takes them in passes, step_pass_vectors, which together hold the same), and the most scalar
// floating-point instructions it may hold: for a kernel without the scalar tail, its final
// reduction trees and widenings; for the range form's units with the tail, also the tail's own
// operations (tail_sums_budget, tail_modes_budget); for the whole kernels with the tail, no limit.
// A main loop the compiler turned scalar holds about L times its vector operations in scalar ones
// and fails a budget; it fails the minimum too unless other code supplies the vectors, as a tail
// loop the compiler vectorizes did in the plants at width 1 of the range form's first adversarial
// round (2026-12-20): the range form's per-bank units with a scalar main loop kept their minima and
// now fail on their budgets, while the whole kernels' per-bank entries, with no budget, can pass so
// (Apple clang 21: free_modes' float ones with a scalar main loop did; a gap that predates the
// range form). Then one line per kernel with the scalar tail on blocks naming its contiguous twin,
// whose counts it must equal (the range form's port-range units excepted: main() says why).
//
// The minima count the operations the source asks for per vector, where no exact transformation
// can remove one: the free increment's two multiply-adds and its product (from the negated
// columns: no negation), the effort sums (P multiply-adds and the multiply-add by y0 each), the
// state update's sum and multiply-add, the velocity's sum, and one multiply-add per port and
// partial sum; a dot block, one multiply-add per port and vector of its four lanes. The range form
// splits these between its units: a mode-range unit holds its pass's per-mode operations and no
// sum, a port-range unit one multiply-add per port of its range and partial sum, and the fused
// apply's port-range unit the next free increment's three operations as well. An unfused build
// (no fast FMA) has more, never fewer.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "bdsm/config.hpp"
#include "bdsm/junctions/substep_idle.hpp"
#include "bdsm/junctions/substep_quiet.hpp"
#include "bdsm/resonators/mode_column.hpp"
#include "bdsm/resonators/mode_kernels.hpp"
#include "bdsm/simd/simd.hpp"

namespace {

namespace kernels = bdsm::kernels;

// Vector floating-point operations per vector of a chunk, at least.
constexpr int free_ops(int P, bool has_e) { return 3 + P + (has_e ? P + 1 : 0); }
constexpr int apply_ops(int P, bool has_e) { return 3 + P + (has_e ? P + 1 : 0); }
constexpr int step_ops(int P, bool has_x, bool has_e) {
  return 9 + 2 * P + (has_x ? P + 1 : 0) + (has_e ? P + 1 : 0);
}
// The range form, per vector: a mode-range unit's per-mode work (free: the increment's 3, and P + 1
// for the known efforts; two-pass apply: the step's 3, and P + 1 for the solved efforts; fused
// apply: the increment's and the step's 6, and P + 1 per effort kind), and a port-range unit's
// multiply-add per port of its range (K of them; the fused apply's two per port and the next free
// increment's 3).
constexpr int free_range_ops(int P, bool has_e) { return 3 + (has_e ? P + 1 : 0); }
constexpr int apply_range_ops(int P, bool has_e) { return 3 + (has_e ? P + 1 : 0); }
constexpr int step_range_ops(int P, bool has_x, bool has_e) {
  return 6 + (has_x ? P + 1 : 0) + (has_e ? P + 1 : 0);
}
constexpr int port_range_ops(int K, bool fused) { return fused ? 3 + 2 * K : K; }

struct Entry {
  const char* symbol;
  std::uintptr_t address;  // keeps the kernel linked
  int min_vector;
  int max_scalar;  // -1: not checked (a kernel with the scalar tail)
};

template <class T, int P>
constexpr int chunk_vectors() {
  return kernels::lanes_for<P>() / kernels::kWidthFor<T, P>;
}

// StringLayout's blocks for P ports (a chunk of every column it stores: its runs, the stride known
// at compile time), and a layout string's own bank (the stride at run time).
template <int P>
using Fixed = kernels::Blocked<static_cast<std::size_t>(kernels::lanes_for<P>()) * (5 + P)>;
using AnyStride = kernels::Blocked<>;

// The final trees: per output sum and pass, a scalar pairwise add, then the adds joining the
// passes' sums and a widening in float (at most 2 per pass); slack 4.
constexpr int scalar_budget(int sums, int passes = 1) { return 2 * passes * sums + 4; }

// A port-range unit with the scalar tail (a bank's own modes) ends in one of two scalar exits, and
// holds both: with no tail slot, each sum's vector tree, as scalar_budget counts it (2); with tail
// slots, each sum's lanes spilled, the tail's slots added onto them (one multiply-add, m
// instructions: 1 where the type fuses it, 2 where it does not, a rounded product and then a sum),
// then the tree over the L lanes (L - 1 adds) and, in float, the widening (1). So per sum at most
// 2 + m + (L - 1) + (1 in float) scalar instructions; slack 4. A main loop the compiler turned scalar
// holds L multiply-adds per sum on top (m instructions each) and fails it: at width 1, round 1's
// plant (artifacts/m3/p3/p3-5k/check-r1/, 2026-12-20), free_port_range's per-bank units held 44
// scalar instructions in double with four ports (this budget: 28) and 36 in float (32), and kept
// enough vectors for their minima.
template <class T, int P>
constexpr int tail_sums_budget(int sums) {
  constexpr int L = kernels::lanes_for<P>();
  constexpr int m = bdsm::kFastFma<T> ? 1 : 2;
  return sums * (2 + m + (L - 1) + (sizeof(T) == 4 ? 1 : 0)) + 4;
}

// A mode-range unit with the scalar tail forms no sum: its scalar instructions are its tail's, the
// per-mode operations (ops, the per-vector minimum's count; a multiply-add m instructions, as above)
// for each of the tail's at most L - 1 modes, which a compiler may unroll fully (Apple clang 21 and
// clang 23 do for x86-64: three copies), or hold once as a loop or as a vectorized loop's scalar
// remainder (on arm64); slack 4. A main loop turned scalar holds L times the per-mode operations on
// top, and its tail at least one copy, and fails it: at width 1, free_mode_range's per-bank units
// held 27 scalar instructions in double with one port and no effort (this budget: 25) and 15 with
// three or four (13), and kept, from the vectorized tail loop, the vectors of their minimum (Apple
// clang 21, 2026-12-20).
template <class T, int P>
constexpr int tail_modes_budget(int ops) {
  return (kernels::lanes_for<P>() - 1) * (bdsm::kFastFma<T> ? 1 : 2) * ops + 4;
}

template <class T, int P, bool X, bool E>
constexpr int step_passes() {
  return kernels::lanes_for<P>() / kernels::kWidthFor<T, P> / kernels::step_pass_vectors<T, P, X, E>();
}

// fused_idle's vector operations per chunk (two vectors of two doubles), at least: per vector the
// jump (1), the map (2 + 2), the efforts (2 per effort; one loop body at run-time K), 2E (4), the
// jumped state's 2E (4, audited), dq (1), one multiply-add per port, x (2) and p_j (2 per effort);
// in float also per chunk q, v, mass, stiff and each weight widened (2 each), and q and v narrowed
// and widened back (4 each).
constexpr int idle_ops(bool is_float, int P, int KD, bool audit) {
  const int k = KD > 0 ? KD : 1;
  const int per_vector = 1 + 4 + 2 * k + 4 + (audit ? 4 : 0) + 1 + P + 2 + 2 * k;
  return 2 * per_vector + (is_float ? 2 * (4 + P) + 8 : 0);
}
// lifted_idle's, at least (its sums are scalar chains): per vector the jump (1), the map (2 + 2),
// the products m v and k q (2), dq where a port takes it (1), and m v_j and k q_0 audited (2); in
// float also per chunk q, v, mass and stiff widened (2 each), and q and v narrowed and widened back
// (4 each).
constexpr int lifted_ops(bool is_float, int P, bool audit) {
  return 2 * (7 + (P > 0 ? 1 : 0) + (audit ? 2 : 0)) + (is_float ? 16 : 0);
}
// quiet_idle's, at least: per vector, once for all its strings, fa (2), fb (1) and the last effort's q
// column (1); and per string the jump (1), the map (2 + 2), the efforts (2 per effort), dq (1), and with
// efforts dy (1), x (2) and p_j (2 per effort): without, its sums are scalar chains.
constexpr int quiet_ops(int S, int KD) {
  return 2 * (3 + (KD > 0 ? 1 : 0) + S * (6 + 2 * KD + (KD > 0 ? 3 + 2 * KD : 0)));
}

}  // namespace

#define BDSM_GUARD_ARGS_FREE(T)                                                                             \
  std::size_t n, T *dv, const T *q, const T *v, const T *ndk, const T *ncq, const T *y0, const T *const *w, \
      const T *e, T h, double *out
#define BDSM_GUARD_ARGS_APPLY(T)                                                                         \
  std::size_t n, T *q, T *v, const T *dv, const T *y0, const T *dsp, const T *const *w, const T *e, T h, \
      double *out
#define BDSM_GUARD_ARGS_STEP(T)                                                                      \
  std::size_t n, T *q, T *v, const T *ndk, const T *ncq, const T *y0, const T *const *w, const T *x, \
      const T *e, T h, double *oe, double *on
#define BDSM_GUARD_ARGS_STRIDE std::size_t s
#define BDSM_GUARD_ARGS_DOT(T) std::size_t n, const T *const *w, const T *x, double *out

// clang-format off
#define BDSM_GUARD_FREE(name, T, P, E, Tail)                                                       \
  extern "C" BDSM_NOINLINE void name(BDSM_GUARD_ARGS_FREE(T)) {                                       \
    kernels::free_modes<T, P, E, Tail>(n, dv, q, v, ndk, ncq, y0, w, e, h, out);                    \
  }
#define BDSM_GUARD_APPLY(name, T, P, E, Tail)                                                      \
  extern "C" BDSM_NOINLINE void name(BDSM_GUARD_ARGS_APPLY(T)) {                                      \
    (void)kernels::apply_modes<T, P, E, false, Tail>(n, q, v, dv, y0, dsp, w, e, h, out);         \
  }
#define BDSM_GUARD_STEP(name, T, P, X, E)                                                          \
  extern "C" BDSM_NOINLINE void name(BDSM_GUARD_ARGS_STEP(T)) {                                       \
    kernels::step_modes<T, P, X, E, false>(n, q, v, ndk, ncq, y0, w, x, e, h, oe, on);              \
  }
// The same kernels in StringLayout's blocks: its runs (Fixed) and a layout string's bank (AnyStride).
#define BDSM_GUARD_STEP_BLK(name, T, P, X, E)                                                      \
  extern "C" BDSM_NOINLINE void name(BDSM_GUARD_ARGS_STEP(T)) {                                       \
    kernels::step_modes<T, P, X, E, false>(n, q, v, ndk, ncq, y0, w, x, e, h, oe, on, Fixed<P>{});  \
  }
#define BDSM_GUARD_FREE_BLK(name, T, P, E)                                                         \
  extern "C" BDSM_NOINLINE void name(BDSM_GUARD_ARGS_FREE(T)) {                                       \
    kernels::free_modes<T, P, E, false>(n, dv, q, v, ndk, ncq, y0, w, e, h, out, Fixed<P>{});       \
  }
#define BDSM_GUARD_APPLY_BLK(name, T, P, E)                                                        \
  extern "C" BDSM_NOINLINE void name(BDSM_GUARD_ARGS_APPLY(T)) {                                      \
    (void)kernels::apply_modes<T, P, E, false, false>(n, q, v, dv, y0, dsp, w, e, h, out, Fixed<P>{}); \
  }
#define BDSM_GUARD_FREE_ANY(name, T, P, E)                                                         \
  extern "C" BDSM_NOINLINE void name(BDSM_GUARD_ARGS_FREE(T), BDSM_GUARD_ARGS_STRIDE) {                 \
    kernels::free_modes<T, P, E, true>(n, dv, q, v, ndk, ncq, y0, w, e, h, out, AnyStride{s});      \
  }
#define BDSM_GUARD_APPLY_ANY(name, T, P, E)                                                        \
  extern "C" BDSM_NOINLINE void name(BDSM_GUARD_ARGS_APPLY(T), BDSM_GUARD_ARGS_STRIDE) {                \
    (void)kernels::apply_modes<T, P, E, false, true>(n, q, v, dv, y0, dsp, w, e, h, out, AnyStride{s}); \
  }

// Each kernel in double (d) and float (f). StringLayout's runs: the fused step (one to three
// ports, every external-effort and effort combination) and the free pass on padded segments;
// ModalBank's per-bank free and apply passes with the scalar tail.
#define BDSM_GUARD_TYPE(t, T)                                                                      \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p1_x0_e0, T, 1, false, false)                                \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p1_x0_e1, T, 1, false, true)                                 \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p1_x1_e0, T, 1, true, false)                                 \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p1_x1_e1, T, 1, true, true)                                  \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p2_x0_e0, T, 2, false, false)                                \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p2_x0_e1, T, 2, false, true)                                 \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p2_x1_e0, T, 2, true, false)                                 \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p2_x1_e1, T, 2, true, true)                                  \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p3_x0_e0, T, 3, false, false)                                \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p3_x0_e1, T, 3, false, true)                                 \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p3_x1_e0, T, 3, true, false)                                 \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p3_x1_e1, T, 3, true, true)                                  \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p4_x0_e0, T, 4, false, false)                                \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p4_x0_e1, T, 4, false, true)                                 \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p4_x1_e0, T, 4, true, false)                                 \
  BDSM_GUARD_STEP(bdsm_guard_step_##t##_p4_x1_e1, T, 4, true, true)                                  \
  BDSM_GUARD_FREE(bdsm_guard_free_pad_##t##_p1_e0, T, 1, false, false)                               \
  BDSM_GUARD_FREE(bdsm_guard_free_pad_##t##_p1_e1, T, 1, true, false)                                \
  BDSM_GUARD_FREE(bdsm_guard_free_pad_##t##_p2_e0, T, 2, false, false)                               \
  BDSM_GUARD_FREE(bdsm_guard_free_pad_##t##_p2_e1, T, 2, true, false)                                \
  BDSM_GUARD_FREE(bdsm_guard_free_pad_##t##_p3_e0, T, 3, false, false)                               \
  BDSM_GUARD_FREE(bdsm_guard_free_pad_##t##_p3_e1, T, 3, true, false)                                \
  BDSM_GUARD_FREE(bdsm_guard_free_pad_##t##_p4_e0, T, 4, false, false)                               \
  BDSM_GUARD_FREE(bdsm_guard_free_pad_##t##_p4_e1, T, 4, true, false)                                \
  BDSM_GUARD_FREE(bdsm_guard_free_bank_##t##_p1_e0, T, 1, false, true)                               \
  BDSM_GUARD_FREE(bdsm_guard_free_bank_##t##_p1_e1, T, 1, true, true)                                \
  BDSM_GUARD_FREE(bdsm_guard_free_bank_##t##_p2_e0, T, 2, false, true)                               \
  BDSM_GUARD_FREE(bdsm_guard_free_bank_##t##_p2_e1, T, 2, true, true)                                \
  BDSM_GUARD_FREE(bdsm_guard_free_bank_##t##_p3_e0, T, 3, false, true)                               \
  BDSM_GUARD_FREE(bdsm_guard_free_bank_##t##_p3_e1, T, 3, true, true)                                \
  BDSM_GUARD_FREE(bdsm_guard_free_bank_##t##_p4_e0, T, 4, false, true)                               \
  BDSM_GUARD_FREE(bdsm_guard_free_bank_##t##_p4_e1, T, 4, true, true)                                \
  BDSM_GUARD_APPLY(bdsm_guard_apply_bank_##t##_p1_e0, T, 1, false, true)                             \
  BDSM_GUARD_APPLY(bdsm_guard_apply_bank_##t##_p1_e1, T, 1, true, true)                              \
  BDSM_GUARD_APPLY(bdsm_guard_apply_bank_##t##_p2_e0, T, 2, false, true)                             \
  BDSM_GUARD_APPLY(bdsm_guard_apply_bank_##t##_p2_e1, T, 2, true, true)                              \
  BDSM_GUARD_APPLY(bdsm_guard_apply_bank_##t##_p3_e0, T, 3, false, true)                             \
  BDSM_GUARD_APPLY(bdsm_guard_apply_bank_##t##_p3_e1, T, 3, true, true)                              \
  BDSM_GUARD_APPLY(bdsm_guard_apply_bank_##t##_p4_e0, T, 4, false, true)                             \
  BDSM_GUARD_APPLY(bdsm_guard_apply_bank_##t##_p4_e1, T, 4, true, true)                              \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p1_x0_e0, T, 1, false, false)                        \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p1_x0_e1, T, 1, false, true)                         \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p1_x1_e0, T, 1, true, false)                         \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p1_x1_e1, T, 1, true, true)                          \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p2_x0_e0, T, 2, false, false)                        \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p2_x0_e1, T, 2, false, true)                         \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p2_x1_e0, T, 2, true, false)                         \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p2_x1_e1, T, 2, true, true)                          \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p3_x0_e0, T, 3, false, false)                        \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p3_x0_e1, T, 3, false, true)                         \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p3_x1_e0, T, 3, true, false)                         \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p3_x1_e1, T, 3, true, true)                          \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p4_x0_e0, T, 4, false, false)                        \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p4_x0_e1, T, 4, false, true)                         \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p4_x1_e0, T, 4, true, false)                         \
  BDSM_GUARD_STEP_BLK(bdsm_guard_step_blk_##t##_p4_x1_e1, T, 4, true, true)                          \
  BDSM_GUARD_FREE_BLK(bdsm_guard_free_blkpad_##t##_p1_e0, T, 1, false)                               \
  BDSM_GUARD_FREE_BLK(bdsm_guard_free_blkpad_##t##_p1_e1, T, 1, true)                                \
  BDSM_GUARD_FREE_BLK(bdsm_guard_free_blkpad_##t##_p2_e0, T, 2, false)                               \
  BDSM_GUARD_FREE_BLK(bdsm_guard_free_blkpad_##t##_p2_e1, T, 2, true)                                \
  BDSM_GUARD_FREE_BLK(bdsm_guard_free_blkpad_##t##_p3_e0, T, 3, false)                               \
  BDSM_GUARD_FREE_BLK(bdsm_guard_free_blkpad_##t##_p3_e1, T, 3, true)                                \
  BDSM_GUARD_FREE_BLK(bdsm_guard_free_blkpad_##t##_p4_e0, T, 4, false)                               \
  BDSM_GUARD_FREE_BLK(bdsm_guard_free_blkpad_##t##_p4_e1, T, 4, true)                                \
  BDSM_GUARD_FREE_ANY(bdsm_guard_free_blkbank_##t##_p1_e0, T, 1, false)                              \
  BDSM_GUARD_FREE_ANY(bdsm_guard_free_blkbank_##t##_p1_e1, T, 1, true)                               \
  BDSM_GUARD_FREE_ANY(bdsm_guard_free_blkbank_##t##_p2_e0, T, 2, false)                              \
  BDSM_GUARD_FREE_ANY(bdsm_guard_free_blkbank_##t##_p2_e1, T, 2, true)                               \
  BDSM_GUARD_FREE_ANY(bdsm_guard_free_blkbank_##t##_p3_e0, T, 3, false)                              \
  BDSM_GUARD_FREE_ANY(bdsm_guard_free_blkbank_##t##_p3_e1, T, 3, true)                               \
  BDSM_GUARD_FREE_ANY(bdsm_guard_free_blkbank_##t##_p4_e0, T, 4, false)                              \
  BDSM_GUARD_FREE_ANY(bdsm_guard_free_blkbank_##t##_p4_e1, T, 4, true)                               \
  BDSM_GUARD_APPLY_ANY(bdsm_guard_apply_blkbank_##t##_p1_e0, T, 1, false)                            \
  BDSM_GUARD_APPLY_ANY(bdsm_guard_apply_blkbank_##t##_p1_e1, T, 1, true)                             \
  BDSM_GUARD_APPLY_ANY(bdsm_guard_apply_blkbank_##t##_p2_e0, T, 2, false)                            \
  BDSM_GUARD_APPLY_ANY(bdsm_guard_apply_blkbank_##t##_p2_e1, T, 2, true)                             \
  BDSM_GUARD_APPLY_ANY(bdsm_guard_apply_blkbank_##t##_p3_e0, T, 3, false)                            \
  BDSM_GUARD_APPLY_ANY(bdsm_guard_apply_blkbank_##t##_p3_e1, T, 3, true)                             \
  BDSM_GUARD_APPLY_ANY(bdsm_guard_apply_blkbank_##t##_p4_e0, T, 4, false)                            \
  BDSM_GUARD_APPLY_ANY(bdsm_guard_apply_blkbank_##t##_p4_e1, T, 4, true)
// The A6 idle commit's passes (substep_idle.hpp), on contiguous columns (Contig, an arena bank's) and
// on a layout string's blocks (its ModeOffsets): fused_idle at P interior ports and KD efforts (0:
// K at run time), audited or not; lifted_idle at P ports (0 to 4), audited or not.
#define BDSM_GUARD_ARGS_IDLE(T) const bdsm::substep_detail::IdleRow<T>* r, int k, double dv, const double* e, void* out
#define BDSM_GUARD_IDLE_CALL(T, P, KD, A, addr)                                                                \
  bdsm::substep_detail::fused_idle<T, P, KD, A>(r->n, k, r->q, r->v, r->mass, r->stiff, r->w, r->c, r->aqq,    \
                                              r->aqv, r->avq, r->avv, r->fa, r->fb, r->uq, r->uv, r->phq,    \
                                              r->phv, dv, e, *static_cast<bdsm::substep_detail::IdleSums*>(out), \
                                              addr)
#define BDSM_GUARD_IDLE(t, T, P, KD, A)                                                                     \
  extern "C" BDSM_NOINLINE void bdsm_guard_idle_##t##_p##P##_k##KD##_a##A(BDSM_GUARD_ARGS_IDLE(T)) {            \
    BDSM_GUARD_IDLE_CALL(T, P, KD, (A) != 0, kernels::Contig{});                                            \
  }                                                                                                       \
  extern "C" BDSM_NOINLINE void bdsm_guard_idle_blk_##t##_p##P##_k##KD##_a##A(BDSM_GUARD_ARGS_IDLE(T),          \
                                                                          std::size_t gap, unsigned sh) { \
    BDSM_GUARD_IDLE_CALL(T, P, KD, (A) != 0, (bdsm::ModeOffsets{gap, sh}));                                   \
  }
#define BDSM_GUARD_LIFTED_CALL(T, P, A, addr)                                                                    \
  bdsm::substep_detail::lifted_idle<T, P, A>(r->n, r->q, r->v, r->mass, r->stiff, r->w, r->c, r->aqq, r->aqv,    \
                                           r->avq, r->avv, dv, *static_cast<bdsm::substep_detail::LiftedSums*>(out), \
                                           addr)
#define BDSM_GUARD_LIFTED(t, T, P, A)                                                                         \
  extern "C" BDSM_NOINLINE void bdsm_guard_lifted_##t##_p##P##_a##A(BDSM_GUARD_ARGS_IDLE(T)) {                    \
    (void)k;                                                                                                \
    (void)e;                                                                                                \
    BDSM_GUARD_LIFTED_CALL(T, P, (A) != 0, kernels::Contig{});                                                \
  }                                                                                                         \
  extern "C" BDSM_NOINLINE void bdsm_guard_lifted_blk_##t##_p##P##_a##A(BDSM_GUARD_ARGS_IDLE(T), std::size_t gap, \
                                                                    unsigned sh) {                          \
    (void)k;                                                                                                \
    (void)e;                                                                                                \
    BDSM_GUARD_LIFTED_CALL(T, P, (A) != 0, (bdsm::ModeOffsets{gap, sh}));                                       \
  }
#define BDSM_GUARD_IDLE_TYPE(t, T)                                                                             \
  BDSM_GUARD_IDLE(t, T, 1, 1, 0) BDSM_GUARD_IDLE(t, T, 1, 2, 0) BDSM_GUARD_IDLE(t, T, 1, 3, 0)                    \
  BDSM_GUARD_IDLE(t, T, 1, 4, 0) BDSM_GUARD_IDLE(t, T, 1, 0, 0) BDSM_GUARD_IDLE(t, T, 2, 1, 0)                    \
  BDSM_GUARD_IDLE(t, T, 2, 2, 0) BDSM_GUARD_IDLE(t, T, 2, 3, 0) BDSM_GUARD_IDLE(t, T, 2, 4, 0)                    \
  BDSM_GUARD_IDLE(t, T, 2, 0, 0) BDSM_GUARD_IDLE(t, T, 3, 1, 0) BDSM_GUARD_IDLE(t, T, 3, 2, 0)                    \
  BDSM_GUARD_IDLE(t, T, 3, 3, 0) BDSM_GUARD_IDLE(t, T, 3, 4, 0) BDSM_GUARD_IDLE(t, T, 3, 0, 0)                    \
  BDSM_GUARD_IDLE(t, T, 4, 1, 0) BDSM_GUARD_IDLE(t, T, 4, 2, 0) BDSM_GUARD_IDLE(t, T, 4, 3, 0)                    \
  BDSM_GUARD_IDLE(t, T, 4, 4, 0) BDSM_GUARD_IDLE(t, T, 4, 0, 0) BDSM_GUARD_IDLE(t, T, 1, 2, 1)                    \
  BDSM_GUARD_IDLE(t, T, 2, 2, 1) BDSM_GUARD_IDLE(t, T, 3, 2, 1) BDSM_GUARD_IDLE(t, T, 4, 2, 1)                    \
  BDSM_GUARD_LIFTED(t, T, 0, 0) BDSM_GUARD_LIFTED(t, T, 1, 0) BDSM_GUARD_LIFTED(t, T, 2, 0)                       \
  BDSM_GUARD_LIFTED(t, T, 3, 0) BDSM_GUARD_LIFTED(t, T, 4, 0) BDSM_GUARD_LIFTED(t, T, 0, 1)                       \
  BDSM_GUARD_LIFTED(t, T, 1, 1) BDSM_GUARD_LIFTED(t, T, 2, 1) BDSM_GUARD_LIFTED(t, T, 3, 1)                       \
  BDSM_GUARD_LIFTED(t, T, 4, 1)
// The quiet keys' pass, in double alone: one string or two twins (S) with KD efforts, on both addressings.
#define BDSM_GUARD_ARGS_QUIET const bdsm::substep_detail::QuietRow *r, bdsm::substep_detail::QuietSums *out
#define BDSM_GUARD_QUIET_CALL(S, KD, A, addr)                                                                \
  bdsm::substep_detail::quiet_idle<KD, S, A>(                                                                \
      r->n, r->stride, r->blocks, r->h, r->q[0], r->v[0], (S) == 2 ? r->q[1] : nullptr,                    \
      (S) == 2 ? r->v[1] : nullptr, r->dv, r->e, out, addr)
#define BDSM_GUARD_QUIET(S, KD)                                                                              \
  extern "C" BDSM_NOINLINE void bdsm_guard_quiet_s##S##_k##KD(BDSM_GUARD_ARGS_QUIET) {                           \
    BDSM_GUARD_QUIET_CALL(S, KD, kernels::Contig, kernels::Contig{});                                        \
  }                                                                                                        \
  extern "C" BDSM_NOINLINE void bdsm_guard_quiet_blk_s##S##_k##KD(BDSM_GUARD_ARGS_QUIET, std::size_t gap,        \
                                                              unsigned sh) {                               \
    BDSM_GUARD_QUIET_CALL(S, KD, bdsm::ModeOffsets, (bdsm::ModeOffsets{gap, sh}));                               \
  }
#define BDSM_GUARD_QUIET_ALL                                                                                 \
  BDSM_GUARD_QUIET(1, 0) BDSM_GUARD_QUIET(1, 2) BDSM_GUARD_QUIET(1, 3) BDSM_GUARD_QUIET(1, 4)                      \
  BDSM_GUARD_QUIET(2, 0) BDSM_GUARD_QUIET(2, 1) BDSM_GUARD_QUIET(2, 2) BDSM_GUARD_QUIET(2, 3)                      \
  BDSM_GUARD_QUIET(2, 4) BDSM_GUARD_QUIET(2, 5) BDSM_GUARD_QUIET(2, 6)
// The board's dot blocks (ModalBank::multi_dot: blocks of eight ports and one of the rest).
#define BDSM_GUARD_DOT(t, T, B)                                                                    \
  extern "C" BDSM_NOINLINE void bdsm_guard_dot_##t##_b##B(BDSM_GUARD_ARGS_DOT(T)) {                     \
    kernels::dot_block<T, B>(n, w, x, out);                                                       \
  }
#define BDSM_GUARD_DOT_TYPE(t, T)                                                                  \
  BDSM_GUARD_DOT(t, T, 1) BDSM_GUARD_DOT(t, T, 2) BDSM_GUARD_DOT(t, T, 3) BDSM_GUARD_DOT(t, T, 4)        \
  BDSM_GUARD_DOT(t, T, 5) BDSM_GUARD_DOT(t, T, 6) BDSM_GUARD_DOT(t, T, 7) BDSM_GUARD_DOT(t, T, 8)
// The range form, through its public entry points (their default width, the backend's), in the
// three forms its callers run: a StringLayout segment's padded blocks (blkpad: the stride known, no
// tail), a bank's own modes on contiguous columns (bank) and on a layout string's blocks (blkbank:
// the stride at run time), the last two with the scalar tail. A port-range unit's symbol takes K
// ports, a0 to a0 + K: the entry point's run-time count folds to K, so the symbol holds the one
// instantiation the count picks. Mode-range units: mrfree, mrapply, mrstep (E: the effort term; X:
// the known efforts'); port-range units: prfree, prapply, prstep.
#define BDSM_RANGE_ADDR_blkpad(P) Fixed<P>{}
#define BDSM_RANGE_ADDR_bank(P) kernels::Contig{}
#define BDSM_RANGE_ADDR_blkbank(P) AnyStride{s}
#define BDSM_RANGE_XARGS_blkpad
#define BDSM_RANGE_XARGS_bank
#define BDSM_RANGE_XARGS_blkbank , BDSM_GUARD_ARGS_STRIDE
#define BDSM_RANGE_TAIL_blkpad false
#define BDSM_RANGE_TAIL_bank true
#define BDSM_RANGE_TAIL_blkbank true
#define BDSM_GUARD_ARGS_MRFREE(T)                                                                              \
  std::size_t m0, std::size_t m1, T *dv, const T *q, const T *v, const T *ndk, const T *ncq, const T *y0,    \
      const T *const *w, const T *e, T h
#define BDSM_GUARD_ARGS_MRAPPLY(T)                                                                             \
  std::size_t m0, std::size_t m1, T *q, T *v, const T *dv, const T *y0, const T *const *w, const T *e, T h
#define BDSM_GUARD_ARGS_MRSTEP(T)                                                                              \
  std::size_t m0, std::size_t m1, T *q, T *v, const T *ndk, const T *ncq, const T *y0, const T *const *w,    \
      const T *x, const T *e, T h
#define BDSM_GUARD_ARGS_PRSUM(T) std::size_t n, int a0, const T *x, const T *const *w, double *out
#define BDSM_GUARD_ARGS_PRSTEP(T)                                                                              \
  std::size_t n, int a0, const T *q, const T *v, const T *ndk, const T *ncq, const T *const *w, T h,         \
      double *oe, double *on
#define BDSM_GUARD_MRFREE(kind, t, T, P, E)                                                                    \
  extern "C" BDSM_NOINLINE void bdsm_guard_mrfree_##kind##_##t##_p##P##_e##E(BDSM_GUARD_ARGS_MRFREE(T)             \
                                                                         BDSM_RANGE_XARGS_##kind) {            \
    kernels::free_mode_range<T, P, (E) != 0, BDSM_RANGE_TAIL_##kind>(m0, m1, dv, q, v, ndk, ncq, y0, w, e, h,  \
                                                                   BDSM_RANGE_ADDR_##kind(P));                 \
  }
#define BDSM_GUARD_MRAPPLY(kind, t, T, P, E)                                                                   \
  extern "C" BDSM_NOINLINE void bdsm_guard_mrapply_##kind##_##t##_p##P##_e##E(BDSM_GUARD_ARGS_MRAPPLY(T)           \
                                                                          BDSM_RANGE_XARGS_##kind) {           \
    kernels::apply_mode_range<T, P, (E) != 0, BDSM_RANGE_TAIL_##kind>(m0, m1, q, v, dv, y0, w, e, h,           \
                                                                    BDSM_RANGE_ADDR_##kind(P));                \
  }
#define BDSM_GUARD_MRSTEP(kind, t, T, P, X, E)                                                                 \
  extern "C" BDSM_NOINLINE void bdsm_guard_mrstep_##kind##_##t##_p##P##_x##X##_e##E(                             \
      BDSM_GUARD_ARGS_MRSTEP(T) BDSM_RANGE_XARGS_##kind) {                                                       \
    kernels::step_mode_range<T, P, (X) != 0, (E) != 0, BDSM_RANGE_TAIL_##kind>(                                \
        m0, m1, q, v, ndk, ncq, y0, w, x, e, h, BDSM_RANGE_ADDR_##kind(P));                                    \
  }
#define BDSM_GUARD_PRFREE(kind, t, T, P, K)                                                                    \
  extern "C" BDSM_NOINLINE void bdsm_guard_prfree_##kind##_##t##_p##P##_k##K(BDSM_GUARD_ARGS_PRSUM(T)              \
                                                                         BDSM_RANGE_XARGS_##kind) {            \
    kernels::free_port_range<T, P, BDSM_RANGE_TAIL_##kind>(n, a0, a0 + (K), x, w, out,                         \
                                                         BDSM_RANGE_ADDR_##kind(P));                           \
  }
#define BDSM_GUARD_PRAPPLY(kind, t, T, P, K)                                                                   \
  extern "C" BDSM_NOINLINE void bdsm_guard_prapply_##kind##_##t##_p##P##_k##K(BDSM_GUARD_ARGS_PRSUM(T)             \
                                                                          BDSM_RANGE_XARGS_##kind) {           \
    kernels::apply_port_range<T, P, BDSM_RANGE_TAIL_##kind>(n, a0, a0 + (K), x, w, out,                        \
                                                          BDSM_RANGE_ADDR_##kind(P));                          \
  }
#define BDSM_GUARD_PRSTEP(kind, t, T, P, K)                                                                    \
  extern "C" BDSM_NOINLINE void bdsm_guard_prstep_##kind##_##t##_p##P##_k##K(BDSM_GUARD_ARGS_PRSTEP(T)             \
                                                                         BDSM_RANGE_XARGS_##kind) {            \
    kernels::step_port_range<T, P, BDSM_RANGE_TAIL_##kind>(n, a0, a0 + (K), q, v, ndk, ncq, w, h, oe, on,      \
                                                         BDSM_RANGE_ADDR_##kind(P));                           \
  }
// The free and two-pass apply forms (F: BDSM_GUARD_MRFREE or BDSM_GUARD_MRAPPLY) at P = 1 to 4 and E = 0,
// 1; the port-range forms (F: BDSM_GUARD_PRFREE or BDSM_GUARD_PRAPPLY) at every K of P = 1 to 4.
#define BDSM_GUARD_MR_PE(F, kind, t, T)                                                                        \
  F(kind, t, T, 1, 0) F(kind, t, T, 1, 1) F(kind, t, T, 2, 0) F(kind, t, T, 2, 1) F(kind, t, T, 3, 0)        \
  F(kind, t, T, 3, 1) F(kind, t, T, 4, 0) F(kind, t, T, 4, 1)
#define BDSM_GUARD_PR_PK(F, kind, t, T)                                                                        \
  F(kind, t, T, 1, 1) F(kind, t, T, 2, 1) F(kind, t, T, 2, 2) F(kind, t, T, 3, 1) F(kind, t, T, 3, 2)        \
  F(kind, t, T, 3, 3) F(kind, t, T, 4, 1) F(kind, t, T, 4, 2) F(kind, t, T, 4, 3) F(kind, t, T, 4, 4)
// What each caller runs: a padded segment, the free pass and the fused apply at every port count; a bank's
// own modes (both addressings), the free pass and the two-pass apply at every port count.
#define BDSM_GUARD_RANGE_TYPE(t, T)                                                                            \
  BDSM_GUARD_MR_PE(BDSM_GUARD_MRFREE, blkpad, t, T)                                                              \
  BDSM_GUARD_MRSTEP(blkpad, t, T, 1, 0, 0) BDSM_GUARD_MRSTEP(blkpad, t, T, 1, 0, 1)                              \
  BDSM_GUARD_MRSTEP(blkpad, t, T, 1, 1, 0) BDSM_GUARD_MRSTEP(blkpad, t, T, 1, 1, 1)                              \
  BDSM_GUARD_MRSTEP(blkpad, t, T, 2, 0, 0) BDSM_GUARD_MRSTEP(blkpad, t, T, 2, 0, 1)                              \
  BDSM_GUARD_MRSTEP(blkpad, t, T, 2, 1, 0) BDSM_GUARD_MRSTEP(blkpad, t, T, 2, 1, 1)                              \
  BDSM_GUARD_MRSTEP(blkpad, t, T, 3, 0, 0) BDSM_GUARD_MRSTEP(blkpad, t, T, 3, 0, 1)                              \
  BDSM_GUARD_MRSTEP(blkpad, t, T, 3, 1, 0) BDSM_GUARD_MRSTEP(blkpad, t, T, 3, 1, 1)                              \
  BDSM_GUARD_MRSTEP(blkpad, t, T, 4, 0, 0) BDSM_GUARD_MRSTEP(blkpad, t, T, 4, 0, 1)                              \
  BDSM_GUARD_MRSTEP(blkpad, t, T, 4, 1, 0) BDSM_GUARD_MRSTEP(blkpad, t, T, 4, 1, 1)                              \
  BDSM_GUARD_PR_PK(BDSM_GUARD_PRFREE, blkpad, t, T)                                                              \
  BDSM_GUARD_PRSTEP(blkpad, t, T, 1, 1) BDSM_GUARD_PRSTEP(blkpad, t, T, 2, 1)                                    \
  BDSM_GUARD_PRSTEP(blkpad, t, T, 2, 2) BDSM_GUARD_PRSTEP(blkpad, t, T, 3, 1)                                    \
  BDSM_GUARD_PRSTEP(blkpad, t, T, 3, 2) BDSM_GUARD_PRSTEP(blkpad, t, T, 3, 3)                                    \
  BDSM_GUARD_PRSTEP(blkpad, t, T, 4, 1) BDSM_GUARD_PRSTEP(blkpad, t, T, 4, 2)                                    \
  BDSM_GUARD_PRSTEP(blkpad, t, T, 4, 3) BDSM_GUARD_PRSTEP(blkpad, t, T, 4, 4)                                    \
  BDSM_GUARD_MR_PE(BDSM_GUARD_MRFREE, bank, t, T) BDSM_GUARD_MR_PE(BDSM_GUARD_MRAPPLY, bank, t, T)                   \
  BDSM_GUARD_PR_PK(BDSM_GUARD_PRFREE, bank, t, T) BDSM_GUARD_PR_PK(BDSM_GUARD_PRAPPLY, bank, t, T)                   \
  BDSM_GUARD_MR_PE(BDSM_GUARD_MRFREE, blkbank, t, T) BDSM_GUARD_MR_PE(BDSM_GUARD_MRAPPLY, blkbank, t, T)             \
  BDSM_GUARD_PR_PK(BDSM_GUARD_PRFREE, blkbank, t, T) BDSM_GUARD_PR_PK(BDSM_GUARD_PRAPPLY, blkbank, t, T)
// clang-format on

BDSM_GUARD_TYPE(d, double)
BDSM_GUARD_TYPE(f, float)
BDSM_GUARD_DOT_TYPE(d, double)
BDSM_GUARD_DOT_TYPE(f, float)
BDSM_GUARD_IDLE_TYPE(d, double)
BDSM_GUARD_IDLE_TYPE(f, float)
BDSM_GUARD_QUIET_ALL
BDSM_GUARD_RANGE_TYPE(d, double)
BDSM_GUARD_RANGE_TYPE(f, float)

namespace {

#define BDSM_GUARD_FN(name) reinterpret_cast<std::uintptr_t>(&name)
#define BDSM_STEP_ENTRY(t, T, P, X, E)                                                                      \
  Entry {                                                                                                   \
    "bdsm_guard_step_" #t "_p" #P "_x" #X "_e" #E, BDSM_GUARD_FN(bdsm_guard_step_##t##_p##P##_x##X##_e##E), \
        chunk_vectors<T, P>() * step_ops(P, X, E),                                                          \
        scalar_budget(2 * P, step_passes<T, P, (X) != 0, (E) != 0>())                                       \
  }
#define BDSM_FREE_ENTRY(kind, t, T, P, E, Tail)                                                            \
  Entry {                                                                                                  \
    "bdsm_guard_free_" #kind "_" #t "_p" #P "_e" #E,                                                       \
        BDSM_GUARD_FN(bdsm_guard_free_##kind##_##t##_p##P##_e##E), chunk_vectors<T, P>() * free_ops(P, E), \
        (Tail) ? -1 : scalar_budget(P)                                                                     \
  }
#define BDSM_APPLY_ENTRY(kind, t, T, P, E, Tail)                                                             \
  Entry {                                                                                                    \
    "bdsm_guard_apply_" #kind "_" #t "_p" #P "_e" #E,                                                        \
        BDSM_GUARD_FN(bdsm_guard_apply_##kind##_##t##_p##P##_e##E), chunk_vectors<T, P>() * apply_ops(P, E), \
        (Tail) ? -1 : scalar_budget(P)                                                                       \
  }
// The blocked kernels, with the same minima (step: StringLayout's runs; blkpad: its padded free
// pass; blkbank: a layout string's own bank, with the tail).
#define BDSM_STEP_BLK_ENTRY(t, T, P, X, E)                            \
  Entry {                                                             \
    "bdsm_guard_step_blk_" #t "_p" #P "_x" #X "_e" #E,                \
        BDSM_GUARD_FN(bdsm_guard_step_blk_##t##_p##P##_x##X##_e##E),  \
        chunk_vectors<T, P>() * step_ops(P, X, E),                    \
        scalar_budget(2 * P, step_passes<T, P, (X) != 0, (E) != 0>()) \
  }
#define BDSM_FREE_BLK_ENTRY(kind, t, T, P, E, Tail)                                                        \
  Entry {                                                                                                  \
    "bdsm_guard_free_" #kind "_" #t "_p" #P "_e" #E,                                                       \
        BDSM_GUARD_FN(bdsm_guard_free_##kind##_##t##_p##P##_e##E), chunk_vectors<T, P>() * free_ops(P, E), \
        (Tail) ? -1 : scalar_budget(P)                                                                     \
  }
#define BDSM_APPLY_BLK_ENTRY(kind, t, T, P, E, Tail)                                                         \
  Entry {                                                                                                    \
    "bdsm_guard_apply_" #kind "_" #t "_p" #P "_e" #E,                                                        \
        BDSM_GUARD_FN(bdsm_guard_apply_##kind##_##t##_p##P##_e##E), chunk_vectors<T, P>() * apply_ops(P, E), \
        (Tail) ? -1 : scalar_budget(P)                                                                       \
  }
#define BDSM_BLK_ENTRIES(t, T)                                                                          \
  BDSM_STEP_BLK_ENTRY(t, T, 1, 0, 0), BDSM_STEP_BLK_ENTRY(t, T, 1, 0, 1),                               \
      BDSM_STEP_BLK_ENTRY(t, T, 1, 1, 0), BDSM_STEP_BLK_ENTRY(t, T, 1, 1, 1),                           \
      BDSM_STEP_BLK_ENTRY(t, T, 2, 0, 0), BDSM_STEP_BLK_ENTRY(t, T, 2, 0, 1),                           \
      BDSM_STEP_BLK_ENTRY(t, T, 2, 1, 0), BDSM_STEP_BLK_ENTRY(t, T, 2, 1, 1),                           \
      BDSM_STEP_BLK_ENTRY(t, T, 3, 0, 0), BDSM_STEP_BLK_ENTRY(t, T, 3, 0, 1),                           \
      BDSM_STEP_BLK_ENTRY(t, T, 3, 1, 0), BDSM_STEP_BLK_ENTRY(t, T, 3, 1, 1),                           \
      BDSM_STEP_BLK_ENTRY(t, T, 4, 0, 0), BDSM_STEP_BLK_ENTRY(t, T, 4, 0, 1),                           \
      BDSM_STEP_BLK_ENTRY(t, T, 4, 1, 0), BDSM_STEP_BLK_ENTRY(t, T, 4, 1, 1),                           \
      BDSM_FREE_BLK_ENTRY(blkpad, t, T, 1, 0, false), BDSM_FREE_BLK_ENTRY(blkpad, t, T, 1, 1, false),   \
      BDSM_FREE_BLK_ENTRY(blkpad, t, T, 2, 0, false), BDSM_FREE_BLK_ENTRY(blkpad, t, T, 2, 1, false),   \
      BDSM_FREE_BLK_ENTRY(blkpad, t, T, 3, 0, false), BDSM_FREE_BLK_ENTRY(blkpad, t, T, 3, 1, false),   \
      BDSM_FREE_BLK_ENTRY(blkpad, t, T, 4, 0, false), BDSM_FREE_BLK_ENTRY(blkpad, t, T, 4, 1, false),   \
      BDSM_FREE_BLK_ENTRY(blkbank, t, T, 1, 0, true), BDSM_FREE_BLK_ENTRY(blkbank, t, T, 1, 1, true),   \
      BDSM_FREE_BLK_ENTRY(blkbank, t, T, 2, 0, true), BDSM_FREE_BLK_ENTRY(blkbank, t, T, 2, 1, true),   \
      BDSM_FREE_BLK_ENTRY(blkbank, t, T, 3, 0, true), BDSM_FREE_BLK_ENTRY(blkbank, t, T, 3, 1, true),   \
      BDSM_FREE_BLK_ENTRY(blkbank, t, T, 4, 0, true), BDSM_FREE_BLK_ENTRY(blkbank, t, T, 4, 1, true),   \
      BDSM_APPLY_BLK_ENTRY(blkbank, t, T, 1, 0, true), BDSM_APPLY_BLK_ENTRY(blkbank, t, T, 1, 1, true), \
      BDSM_APPLY_BLK_ENTRY(blkbank, t, T, 2, 0, true), BDSM_APPLY_BLK_ENTRY(blkbank, t, T, 2, 1, true), \
      BDSM_APPLY_BLK_ENTRY(blkbank, t, T, 3, 0, true), BDSM_APPLY_BLK_ENTRY(blkbank, t, T, 3, 1, true), \
      BDSM_APPLY_BLK_ENTRY(blkbank, t, T, 4, 0, true), BDSM_APPLY_BLK_ENTRY(blkbank, t, T, 4, 1, true)
#define BDSM_ENTRIES(t, T)                                                                            \
  BDSM_STEP_ENTRY(t, T, 1, 0, 0), BDSM_STEP_ENTRY(t, T, 1, 0, 1), BDSM_STEP_ENTRY(t, T, 1, 1, 0),     \
      BDSM_STEP_ENTRY(t, T, 1, 1, 1), BDSM_STEP_ENTRY(t, T, 2, 0, 0), BDSM_STEP_ENTRY(t, T, 2, 0, 1), \
      BDSM_STEP_ENTRY(t, T, 2, 1, 0), BDSM_STEP_ENTRY(t, T, 2, 1, 1), BDSM_STEP_ENTRY(t, T, 3, 0, 0), \
      BDSM_STEP_ENTRY(t, T, 3, 0, 1), BDSM_STEP_ENTRY(t, T, 3, 1, 0), BDSM_STEP_ENTRY(t, T, 3, 1, 1), \
      BDSM_STEP_ENTRY(t, T, 4, 0, 0), BDSM_STEP_ENTRY(t, T, 4, 0, 1), BDSM_STEP_ENTRY(t, T, 4, 1, 0), \
      BDSM_STEP_ENTRY(t, T, 4, 1, 1), BDSM_FREE_ENTRY(pad, t, T, 1, 0, false),                        \
      BDSM_FREE_ENTRY(pad, t, T, 1, 1, false), BDSM_FREE_ENTRY(pad, t, T, 2, 0, false),               \
      BDSM_FREE_ENTRY(pad, t, T, 2, 1, false), BDSM_FREE_ENTRY(pad, t, T, 3, 0, false),               \
      BDSM_FREE_ENTRY(pad, t, T, 3, 1, false), BDSM_FREE_ENTRY(pad, t, T, 4, 0, false),               \
      BDSM_FREE_ENTRY(pad, t, T, 4, 1, false), BDSM_FREE_ENTRY(bank, t, T, 1, 0, true),               \
      BDSM_FREE_ENTRY(bank, t, T, 1, 1, true), BDSM_FREE_ENTRY(bank, t, T, 2, 0, true),               \
      BDSM_FREE_ENTRY(bank, t, T, 2, 1, true), BDSM_FREE_ENTRY(bank, t, T, 3, 0, true),               \
      BDSM_FREE_ENTRY(bank, t, T, 3, 1, true), BDSM_FREE_ENTRY(bank, t, T, 4, 0, true),               \
      BDSM_FREE_ENTRY(bank, t, T, 4, 1, true), BDSM_APPLY_ENTRY(bank, t, T, 1, 0, true),              \
      BDSM_APPLY_ENTRY(bank, t, T, 1, 1, true), BDSM_APPLY_ENTRY(bank, t, T, 2, 0, true),             \
      BDSM_APPLY_ENTRY(bank, t, T, 2, 1, true), BDSM_APPLY_ENTRY(bank, t, T, 3, 0, true),             \
      BDSM_APPLY_ENTRY(bank, t, T, 3, 1, true), BDSM_APPLY_ENTRY(bank, t, T, 4, 0, true),             \
      BDSM_APPLY_ENTRY(bank, t, T, 4, 1, true)

// A dot block: one multiply-add per port and vector of its four lanes; it has the scalar tail.
#define BDSM_DOT_ENTRY(t, T, B)                                                 \
  Entry{"bdsm_guard_dot_" #t "_b" #B, BDSM_GUARD_FN(bdsm_guard_dot_##t##_b##B), \
        B * (kernels::kDotLanes / bdsm::simd::chunk_width<T, kernels::kDotLanes>()), -1}
#define BDSM_DOT_ENTRIES(t, T)                                                                        \
  BDSM_DOT_ENTRY(t, T, 1), BDSM_DOT_ENTRY(t, T, 2), BDSM_DOT_ENTRY(t, T, 3), BDSM_DOT_ENTRY(t, T, 4), \
      BDSM_DOT_ENTRY(t, T, 5), BDSM_DOT_ENTRY(t, T, 6), BDSM_DOT_ENTRY(t, T, 7), BDSM_DOT_ENTRY(t, T, 8)

// The idle passes, each with its minimum on both addressings (both have the scalar tail).
#define BDSM_IDLE_ENTRY(t, T, P, KD, A)                                                                      \
  Entry{"bdsm_guard_idle_" #t "_p" #P "_k" #KD "_a" #A,                                                      \
        BDSM_GUARD_FN(bdsm_guard_idle_##t##_p##P##_k##KD##_a##A), idle_ops(sizeof(T) == 4, P, KD, (A) != 0), \
        -1},                                                                                                 \
      Entry{"bdsm_guard_idle_blk_" #t "_p" #P "_k" #KD "_a" #A,                                              \
            BDSM_GUARD_FN(bdsm_guard_idle_blk_##t##_p##P##_k##KD##_a##A),                                    \
            idle_ops(sizeof(T) == 4, P, KD, (A) != 0), -1}
#define BDSM_LIFTED_ENTRY(t, T, P, A)                                                                        \
  Entry{"bdsm_guard_lifted_" #t "_p" #P "_a" #A, BDSM_GUARD_FN(bdsm_guard_lifted_##t##_p##P##_a##A),         \
        lifted_ops(sizeof(T) == 4, P, (A) != 0), -1},                                                        \
      Entry{"bdsm_guard_lifted_blk_" #t "_p" #P "_a" #A,                                                     \
            BDSM_GUARD_FN(bdsm_guard_lifted_blk_##t##_p##P##_a##A), lifted_ops(sizeof(T) == 4, P, (A) != 0), \
            -1}
#define BDSM_QUIET_ENTRY(S, KD)                                                                           \
  Entry{"bdsm_guard_quiet_s" #S "_k" #KD, BDSM_GUARD_FN(bdsm_guard_quiet_s##S##_k##KD), quiet_ops(S, KD), \
        -1},                                                                                              \
      Entry{"bdsm_guard_quiet_blk_s" #S "_k" #KD, BDSM_GUARD_FN(bdsm_guard_quiet_blk_s##S##_k##KD),       \
            quiet_ops(S, KD), -1}
#define BDSM_QUIET_ENTRIES                                                                            \
  BDSM_QUIET_ENTRY(1, 0), BDSM_QUIET_ENTRY(1, 2), BDSM_QUIET_ENTRY(1, 3), BDSM_QUIET_ENTRY(1, 4),     \
      BDSM_QUIET_ENTRY(2, 0), BDSM_QUIET_ENTRY(2, 1), BDSM_QUIET_ENTRY(2, 2), BDSM_QUIET_ENTRY(2, 3), \
      BDSM_QUIET_ENTRY(2, 4), BDSM_QUIET_ENTRY(2, 5), BDSM_QUIET_ENTRY(2, 6)
#define BDSM_IDLE_ENTRIES(t, T)                                                                       \
  BDSM_IDLE_ENTRY(t, T, 1, 1, 0), BDSM_IDLE_ENTRY(t, T, 1, 2, 0), BDSM_IDLE_ENTRY(t, T, 1, 3, 0),     \
      BDSM_IDLE_ENTRY(t, T, 1, 4, 0), BDSM_IDLE_ENTRY(t, T, 1, 0, 0), BDSM_IDLE_ENTRY(t, T, 2, 1, 0), \
      BDSM_IDLE_ENTRY(t, T, 2, 2, 0), BDSM_IDLE_ENTRY(t, T, 2, 3, 0), BDSM_IDLE_ENTRY(t, T, 2, 4, 0), \
      BDSM_IDLE_ENTRY(t, T, 2, 0, 0), BDSM_IDLE_ENTRY(t, T, 3, 1, 0), BDSM_IDLE_ENTRY(t, T, 3, 2, 0), \
      BDSM_IDLE_ENTRY(t, T, 3, 3, 0), BDSM_IDLE_ENTRY(t, T, 3, 4, 0), BDSM_IDLE_ENTRY(t, T, 3, 0, 0), \
      BDSM_IDLE_ENTRY(t, T, 4, 1, 0), BDSM_IDLE_ENTRY(t, T, 4, 2, 0), BDSM_IDLE_ENTRY(t, T, 4, 3, 0), \
      BDSM_IDLE_ENTRY(t, T, 4, 4, 0), BDSM_IDLE_ENTRY(t, T, 4, 0, 0), BDSM_IDLE_ENTRY(t, T, 1, 2, 1), \
      BDSM_IDLE_ENTRY(t, T, 2, 2, 1), BDSM_IDLE_ENTRY(t, T, 3, 2, 1), BDSM_IDLE_ENTRY(t, T, 4, 2, 1), \
      BDSM_LIFTED_ENTRY(t, T, 0, 0), BDSM_LIFTED_ENTRY(t, T, 1, 0), BDSM_LIFTED_ENTRY(t, T, 2, 0),    \
      BDSM_LIFTED_ENTRY(t, T, 3, 0), BDSM_LIFTED_ENTRY(t, T, 4, 0), BDSM_LIFTED_ENTRY(t, T, 0, 1),    \
      BDSM_LIFTED_ENTRY(t, T, 1, 1), BDSM_LIFTED_ENTRY(t, T, 2, 1), BDSM_LIFTED_ENTRY(t, T, 3, 1),    \
      BDSM_LIFTED_ENTRY(t, T, 4, 1)

// The range form's units: a mode-range unit's per-mode minimum per vector, with no scalar budget to
// speak of where it has no tail (it forms no sum: scalar_budget(0) is the slack) and its tail's
// operations where it has one (tail_modes_budget); a port-range unit's K ports' multiply-adds (the
// fused apply's increment too), with its K sums' trees (2 K for the fused apply's) where it has no
// tail, and with the tail its K sums' two exits (tail_sums_budget). So every range-form entry has a
// scalar budget. Each entry macro ends in its comma, so that the lists above (BDSM_GUARD_MR_PE,
// BDSM_GUARD_PR_PK) serve the entries as they serve the functions.
// clang-format off
#define BDSM_MRFREE_ENTRY(kind, t, T, P, E)                                                                  \
  Entry{"bdsm_guard_mrfree_" #kind "_" #t "_p" #P "_e" #E,                                                   \
        BDSM_GUARD_FN(bdsm_guard_mrfree_##kind##_##t##_p##P##_e##E),                                           \
        chunk_vectors<T, P>() * free_range_ops(P, (E) != 0),                                               \
        BDSM_RANGE_TAIL_##kind ? tail_modes_budget<T, P>(free_range_ops(P, (E) != 0)) : scalar_budget(0)},
#define BDSM_MRAPPLY_ENTRY(kind, t, T, P, E)                                                                 \
  Entry{"bdsm_guard_mrapply_" #kind "_" #t "_p" #P "_e" #E,                                                  \
        BDSM_GUARD_FN(bdsm_guard_mrapply_##kind##_##t##_p##P##_e##E),                                          \
        chunk_vectors<T, P>() * apply_range_ops(P, (E) != 0),                                              \
        BDSM_RANGE_TAIL_##kind ? tail_modes_budget<T, P>(apply_range_ops(P, (E) != 0)) : scalar_budget(0)},
#define BDSM_MRSTEP_ENTRY(kind, t, T, P, X, E)                                                               \
  Entry{"bdsm_guard_mrstep_" #kind "_" #t "_p" #P "_x" #X "_e" #E,                                           \
        BDSM_GUARD_FN(bdsm_guard_mrstep_##kind##_##t##_p##P##_x##X##_e##E),                                    \
        chunk_vectors<T, P>() * step_range_ops(P, (X) != 0, (E) != 0),                                     \
        BDSM_RANGE_TAIL_##kind ? tail_modes_budget<T, P>(step_range_ops(P, (X) != 0, (E) != 0))              \
                             : scalar_budget(0)},
#define BDSM_PRFREE_ENTRY(kind, t, T, P, K)                                                                  \
  Entry{"bdsm_guard_prfree_" #kind "_" #t "_p" #P "_k" #K,                                                   \
        BDSM_GUARD_FN(bdsm_guard_prfree_##kind##_##t##_p##P##_k##K),                                           \
        chunk_vectors<T, P>() * port_range_ops(K, false),                                                  \
        BDSM_RANGE_TAIL_##kind ? tail_sums_budget<T, P>(K) : scalar_budget(K)},
#define BDSM_PRAPPLY_ENTRY(kind, t, T, P, K)                                                                 \
  Entry{"bdsm_guard_prapply_" #kind "_" #t "_p" #P "_k" #K,                                                  \
        BDSM_GUARD_FN(bdsm_guard_prapply_##kind##_##t##_p##P##_k##K),                                          \
        chunk_vectors<T, P>() * port_range_ops(K, false),                                                  \
        BDSM_RANGE_TAIL_##kind ? tail_sums_budget<T, P>(K) : scalar_budget(K)},
#define BDSM_PRSTEP_ENTRY(kind, t, T, P, K)                                                                  \
  Entry{"bdsm_guard_prstep_" #kind "_" #t "_p" #P "_k" #K,                                                   \
        BDSM_GUARD_FN(bdsm_guard_prstep_##kind##_##t##_p##P##_k##K),                                           \
        chunk_vectors<T, P>() * port_range_ops(K, true), BDSM_RANGE_TAIL_##kind ? -1 : scalar_budget(2 * (K))},
#define BDSM_RANGE_ENTRIES(t, T)                                                                             \
  BDSM_GUARD_MR_PE(BDSM_MRFREE_ENTRY, blkpad, t, T)                                                            \
  BDSM_MRSTEP_ENTRY(blkpad, t, T, 1, 0, 0) BDSM_MRSTEP_ENTRY(blkpad, t, T, 1, 0, 1)                            \
  BDSM_MRSTEP_ENTRY(blkpad, t, T, 1, 1, 0) BDSM_MRSTEP_ENTRY(blkpad, t, T, 1, 1, 1)                            \
  BDSM_MRSTEP_ENTRY(blkpad, t, T, 2, 0, 0) BDSM_MRSTEP_ENTRY(blkpad, t, T, 2, 0, 1)                            \
  BDSM_MRSTEP_ENTRY(blkpad, t, T, 2, 1, 0) BDSM_MRSTEP_ENTRY(blkpad, t, T, 2, 1, 1)                            \
  BDSM_MRSTEP_ENTRY(blkpad, t, T, 3, 0, 0) BDSM_MRSTEP_ENTRY(blkpad, t, T, 3, 0, 1)                            \
  BDSM_MRSTEP_ENTRY(blkpad, t, T, 3, 1, 0) BDSM_MRSTEP_ENTRY(blkpad, t, T, 3, 1, 1)                            \
  BDSM_MRSTEP_ENTRY(blkpad, t, T, 4, 0, 0) BDSM_MRSTEP_ENTRY(blkpad, t, T, 4, 0, 1)                            \
  BDSM_MRSTEP_ENTRY(blkpad, t, T, 4, 1, 0) BDSM_MRSTEP_ENTRY(blkpad, t, T, 4, 1, 1)                            \
  BDSM_GUARD_PR_PK(BDSM_PRFREE_ENTRY, blkpad, t, T)                                                            \
  BDSM_PRSTEP_ENTRY(blkpad, t, T, 1, 1) BDSM_PRSTEP_ENTRY(blkpad, t, T, 2, 1)                                  \
  BDSM_PRSTEP_ENTRY(blkpad, t, T, 2, 2) BDSM_PRSTEP_ENTRY(blkpad, t, T, 3, 1)                                  \
  BDSM_PRSTEP_ENTRY(blkpad, t, T, 3, 2) BDSM_PRSTEP_ENTRY(blkpad, t, T, 3, 3)                                  \
  BDSM_PRSTEP_ENTRY(blkpad, t, T, 4, 1) BDSM_PRSTEP_ENTRY(blkpad, t, T, 4, 2)                                  \
  BDSM_PRSTEP_ENTRY(blkpad, t, T, 4, 3) BDSM_PRSTEP_ENTRY(blkpad, t, T, 4, 4)                                  \
  BDSM_GUARD_MR_PE(BDSM_MRFREE_ENTRY, bank, t, T) BDSM_GUARD_MR_PE(BDSM_MRAPPLY_ENTRY, bank, t, T)                 \
  BDSM_GUARD_PR_PK(BDSM_PRFREE_ENTRY, bank, t, T) BDSM_GUARD_PR_PK(BDSM_PRAPPLY_ENTRY, bank, t, T)                 \
  BDSM_GUARD_MR_PE(BDSM_MRFREE_ENTRY, blkbank, t, T) BDSM_GUARD_MR_PE(BDSM_MRAPPLY_ENTRY, blkbank, t, T)           \
  BDSM_GUARD_PR_PK(BDSM_PRFREE_ENTRY, blkbank, t, T) BDSM_GUARD_PR_PK(BDSM_PRAPPLY_ENTRY, blkbank, t, T)
// clang-format on

const Entry kEntries[] = {
    BDSM_ENTRIES(d, double),      BDSM_ENTRIES(f, float),
    BDSM_BLK_ENTRIES(d, double),  BDSM_BLK_ENTRIES(f, float),
    BDSM_DOT_ENTRIES(d, double),  BDSM_DOT_ENTRIES(f, float),
    BDSM_IDLE_ENTRIES(d, double), BDSM_IDLE_ENTRIES(f, float),
    BDSM_QUIET_ENTRIES,           BDSM_RANGE_ENTRIES(d, double) BDSM_RANGE_ENTRIES(f, float)};

const char* arch() {
#if defined(__aarch64__)
  return "arm64";
#elif defined(__x86_64__)
  return "x86_64";
#else
  return "other";
#endif
}

}  // namespace

int main() {
  std::printf("backend %s arch %s fast_fma_float %d fast_fma_double %d width_double %d width_float %d\n",
              bdsm::simd::to_string(bdsm::simd::kBackend), arch(), bdsm::kFastFma<float> ? 1 : 0,
              bdsm::kFastFma<double> ? 1 : 0, bdsm::simd::kWidth<double>, bdsm::simd::kWidth<float>);
  for (const Entry& e : kEntries) {
    std::printf("kernel %s %d %d %llx\n", e.symbol, e.min_vector, e.max_scalar,
                static_cast<unsigned long long>(e.address));
  }
  // Each kernel with the scalar tail on blocks and its contiguous twin hold the same
  // floating-point instructions (the range form's mode-range units too: mrfree and mrapply in
  // blkbank against bank): the same explicit vectors, and a tail (fewer than a chunk's modes,
  // in the bank's last block: a block is a kernel chunk; on moved base pointers) the compiler
  // vectorized alike (mode_kernels.hpp, "Addressing"; since the negated columns no sign depends on
  // which tail modes run in vectors, "Signs", so this guards the blocked tail's speed).
  // check_simd_guard.py requires it where the twins' type fuses its multiply-add (kFastFma<T>: arm64,
  // and x86-64 with FMA) and reports a difference elsewhere as a note (x86-64 at the SSE2 floor under
  // CI's clang 18 and 20 and AppleClang: an instruction or two). The padded kernels hold only explicit
  // vectors, and their counts may differ where the compiler unrolls or schedules the two forms apart
  // (clang -O3: two vector adds in the two-port double step); their minima and scalar budgets above
  // guard them. So do the range form's port-range units' (prfree, prapply, with the tail
  // tail_sums_budget), which have no twin: their per-mode work is their explicit vectors, and their
  // tail and trees are a few scalar operations whose vector and scalar mix the compilers vary
  // between the two forms, by an instruction or two (on 2026-12-20, GCC 16 vectorized part of one
  // contiguous float tail only; Apple clang 21, with the tail's base pointers moved before its loop,
  // widened two of four float sums together in one form only).
  constexpr const char* kBlocked = "_blkbank_";
  constexpr const char* kPortRange = "bdsm_guard_pr";
  for (const Entry& e : kEntries) {
    std::string twin = e.symbol;
    if (twin.starts_with(kPortRange)) continue;
    if (const std::size_t at = twin.find(kBlocked); at != std::string::npos) {
      twin.replace(at, std::strlen(kBlocked), "_bank_");
      std::printf("twin %s %s\n", e.symbol, twin.c_str());
    }
  }
  // fused_idle on a layout string's blocks and on contiguous columns: the same instructions, its
  // chunk loops differing only in where they load and store, its tails one loop on moved base
  // pointers (substep_idle.hpp). lifted_idle has no twin: its chains are scalar code, which the
  // compiler may vectorize in part, and alike or not in its two forms (LLVM 23 did not, in one
  // float form); its minimum above guards its explicit vectors in both.
  constexpr const char* kIdleBlocked = "_idle_blk_";
  for (const Entry& e : kEntries) {
    std::string twin = e.symbol;
    if (const std::size_t at = twin.find(kIdleBlocked); at != std::string::npos) {
      twin.replace(at, std::strlen(kIdleBlocked), "_idle_");
      std::printf("twin %s %s\n", e.symbol, twin.c_str());
    }
  }
  return 0;
}
