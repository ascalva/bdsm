// The SIMD guard (ADR-0003 6.2: "a benchmark or an instruction-count check guards every one"):
// every string kernel the audio path runs, on contiguous columns and on StringLayout's blocks
// (ADR-0003 6.3), the padded ones with the inert chunk's zero StringLayout's three- and four-port
// runs pass at run time (mode_kernels.hpp, "Padding"), and the dot blocks of ModalBank's generic
// path (a board's flow sums, one to eight ports: kernels::dot_block), compiled as the build compiles
// the core (the same flags, one instruction-set
// level), out of line under a fixed name, so that check_simd_guard.py can count its instructions
// in this executable's object code. Run, the executable prints one line per kernel: its symbol,
// the least number of vector floating-point instructions its main loops hold (one chunk: J = L / W
// vectors, each with the per-vector operations counted below; the padded fused step takes them in
// passes, step_pass_vectors, which together hold the same), and, for a kernel without the scalar
// tail, the most scalar floating-point instructions it may hold (the final reduction trees and
// widenings). A kernel the compiler turned scalar holds no vector instruction and about L times
// its vector count in scalar ones, and fails both. Then one line per kernel with the scalar tail
// on blocks naming its contiguous twin, whose counts it must equal.
//
// The minima count the operations the source asks for per vector, where no exact transformation
// can remove one: the free increment's two multiply-adds and its product (its negation can fold
// into a subtraction), the effort sums (P multiply-adds and the multiply-add by y0 each), the
// state update's sum and multiply-add, the velocity's sum, and one multiply-add per port and
// partial sum; a dot block, one multiply-add per port and vector of its four lanes. An unfused build
// (no fast FMA) has more, never fewer.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "pm/config.hpp"
#include "pm/resonators/mode_kernels.hpp"
#include "pm/simd/simd.hpp"

namespace {

namespace kernels = pm::kernels;

// Vector floating-point operations per vector of a chunk, at least.
constexpr int free_ops(int P, bool has_e) { return 3 + P + (has_e ? P + 1 : 0); }
constexpr int apply_ops(int P, bool has_e) { return 3 + P + (has_e ? P + 1 : 0); }
constexpr int step_ops(int P, bool has_x, bool has_e) {
  return 9 + 2 * P + (has_x ? P + 1 : 0) + (has_e ? P + 1 : 0);
}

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

template <class T, int P, bool X, bool E>
constexpr int step_passes() {
  return kernels::lanes_for<P>() / kernels::kWidthFor<T, P> / kernels::step_pass_vectors<T, P, X, E>();
}

}  // namespace

#define PM_GUARD_ARGS_FREE(T)                                                                             \
  std::size_t n, T *dv, const T *q, const T *v, const T *dk, const T *cq, const T *y0, const T *const *w, \
      const T *e, T h, double *out
#define PM_GUARD_ARGS_APPLY(T)                                                                           \
  std::size_t n, T *q, T *v, const T *dv, const T *y0, const T *dsp, const T *const *w, const T *e, T h, \
      double *out
#define PM_GUARD_ARGS_STEP(T)                                                                      \
  std::size_t n, T *q, T *v, const T *dk, const T *cq, const T *y0, const T *const *w, const T *x, \
      const T *e, T h, double *oe, double *on
#define PM_GUARD_ARGS_STRIDE std::size_t s
#define PM_GUARD_ARGS_DOT(T) std::size_t n, const T *const *w, const T *x, double *out

// clang-format off
#define PM_GUARD_FREE(name, T, P, E, Tail)                                                       \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_FREE(T)) {                                       \
    kernels::free_modes<T, P, E, Tail>(n, dv, q, v, dk, cq, y0, w, e, h, out);                    \
  }
#define PM_GUARD_APPLY(name, T, P, E, Tail)                                                      \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_APPLY(T)) {                                      \
    (void)kernels::apply_modes<T, P, E, false, Tail>(n, q, v, dv, y0, dsp, w, e, h, out);         \
  }
#define PM_GUARD_STEP(name, T, P, X, E)                                                          \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_STEP(T)) {                                       \
    kernels::step_modes<T, P, X, E, false>(n, q, v, dk, cq, y0, w, x, e, h, oe, on);              \
  }
// The same kernels in StringLayout's blocks: its runs (Fixed) and a layout string's bank (AnyStride).
#define PM_GUARD_STEP_BLK(name, T, P, X, E)                                                      \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_STEP(T)) {                                       \
    kernels::step_modes<T, P, X, E, false>(n, q, v, dk, cq, y0, w, x, e, h, oe, on, Fixed<P>{});  \
  }
#define PM_GUARD_FREE_BLK(name, T, P, E)                                                         \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_FREE(T)) {                                       \
    kernels::free_modes<T, P, E, false>(n, dv, q, v, dk, cq, y0, w, e, h, out, Fixed<P>{});       \
  }
#define PM_GUARD_APPLY_BLK(name, T, P, E)                                                        \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_APPLY(T)) {                                      \
    (void)kernels::apply_modes<T, P, E, false, false>(n, q, v, dv, y0, dsp, w, e, h, out, Fixed<P>{}); \
  }
#define PM_GUARD_FREE_ANY(name, T, P, E)                                                         \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_FREE(T), PM_GUARD_ARGS_STRIDE) {                 \
    kernels::free_modes<T, P, E, true>(n, dv, q, v, dk, cq, y0, w, e, h, out, AnyStride{s});      \
  }
#define PM_GUARD_APPLY_ANY(name, T, P, E)                                                        \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_APPLY(T), PM_GUARD_ARGS_STRIDE) {                \
    (void)kernels::apply_modes<T, P, E, false, true>(n, q, v, dv, y0, dsp, w, e, h, out, AnyStride{s}); \
  }

// Each kernel in double (d) and float (f). StringLayout's runs: the fused step (one to three
// ports, every external-effort and effort combination) and the free pass on padded segments,
// the four-port apply; ModalBank's per-bank free and apply passes with the scalar tail.
#define PM_GUARD_TYPE(t, T)                                                                      \
  PM_GUARD_STEP(pm_guard_step_##t##_p1_x0_e0, T, 1, false, false)                                \
  PM_GUARD_STEP(pm_guard_step_##t##_p1_x0_e1, T, 1, false, true)                                 \
  PM_GUARD_STEP(pm_guard_step_##t##_p1_x1_e0, T, 1, true, false)                                 \
  PM_GUARD_STEP(pm_guard_step_##t##_p1_x1_e1, T, 1, true, true)                                  \
  PM_GUARD_STEP(pm_guard_step_##t##_p2_x0_e0, T, 2, false, false)                                \
  PM_GUARD_STEP(pm_guard_step_##t##_p2_x0_e1, T, 2, false, true)                                 \
  PM_GUARD_STEP(pm_guard_step_##t##_p2_x1_e0, T, 2, true, false)                                 \
  PM_GUARD_STEP(pm_guard_step_##t##_p2_x1_e1, T, 2, true, true)                                  \
  PM_GUARD_STEP(pm_guard_step_##t##_p3_x0_e0, T, 3, false, false)                                \
  PM_GUARD_STEP(pm_guard_step_##t##_p3_x0_e1, T, 3, false, true)                                 \
  PM_GUARD_STEP(pm_guard_step_##t##_p3_x1_e0, T, 3, true, false)                                 \
  PM_GUARD_STEP(pm_guard_step_##t##_p3_x1_e1, T, 3, true, true)                                  \
  PM_GUARD_FREE(pm_guard_free_pad_##t##_p1_e0, T, 1, false, false)                               \
  PM_GUARD_FREE(pm_guard_free_pad_##t##_p1_e1, T, 1, true, false)                                \
  PM_GUARD_FREE(pm_guard_free_pad_##t##_p2_e0, T, 2, false, false)                               \
  PM_GUARD_FREE(pm_guard_free_pad_##t##_p2_e1, T, 2, true, false)                                \
  PM_GUARD_FREE(pm_guard_free_pad_##t##_p3_e0, T, 3, false, false)                               \
  PM_GUARD_FREE(pm_guard_free_pad_##t##_p3_e1, T, 3, true, false)                                \
  PM_GUARD_FREE(pm_guard_free_pad_##t##_p4_e0, T, 4, false, false)                               \
  PM_GUARD_FREE(pm_guard_free_pad_##t##_p4_e1, T, 4, true, false)                                \
  PM_GUARD_APPLY(pm_guard_apply_pad_##t##_p4_e0, T, 4, false, false)                             \
  PM_GUARD_APPLY(pm_guard_apply_pad_##t##_p4_e1, T, 4, true, false)                              \
  PM_GUARD_FREE(pm_guard_free_bank_##t##_p1_e0, T, 1, false, true)                               \
  PM_GUARD_FREE(pm_guard_free_bank_##t##_p1_e1, T, 1, true, true)                                \
  PM_GUARD_FREE(pm_guard_free_bank_##t##_p2_e0, T, 2, false, true)                               \
  PM_GUARD_FREE(pm_guard_free_bank_##t##_p2_e1, T, 2, true, true)                                \
  PM_GUARD_FREE(pm_guard_free_bank_##t##_p3_e0, T, 3, false, true)                               \
  PM_GUARD_FREE(pm_guard_free_bank_##t##_p3_e1, T, 3, true, true)                                \
  PM_GUARD_FREE(pm_guard_free_bank_##t##_p4_e0, T, 4, false, true)                               \
  PM_GUARD_FREE(pm_guard_free_bank_##t##_p4_e1, T, 4, true, true)                                \
  PM_GUARD_APPLY(pm_guard_apply_bank_##t##_p1_e0, T, 1, false, true)                             \
  PM_GUARD_APPLY(pm_guard_apply_bank_##t##_p1_e1, T, 1, true, true)                              \
  PM_GUARD_APPLY(pm_guard_apply_bank_##t##_p2_e0, T, 2, false, true)                             \
  PM_GUARD_APPLY(pm_guard_apply_bank_##t##_p2_e1, T, 2, true, true)                              \
  PM_GUARD_APPLY(pm_guard_apply_bank_##t##_p3_e0, T, 3, false, true)                             \
  PM_GUARD_APPLY(pm_guard_apply_bank_##t##_p3_e1, T, 3, true, true)                              \
  PM_GUARD_APPLY(pm_guard_apply_bank_##t##_p4_e0, T, 4, false, true)                             \
  PM_GUARD_APPLY(pm_guard_apply_bank_##t##_p4_e1, T, 4, true, true)                              \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p1_x0_e0, T, 1, false, false)                        \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p1_x0_e1, T, 1, false, true)                         \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p1_x1_e0, T, 1, true, false)                         \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p1_x1_e1, T, 1, true, true)                          \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p2_x0_e0, T, 2, false, false)                        \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p2_x0_e1, T, 2, false, true)                         \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p2_x1_e0, T, 2, true, false)                         \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p2_x1_e1, T, 2, true, true)                          \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p3_x0_e0, T, 3, false, false)                        \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p3_x0_e1, T, 3, false, true)                         \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p3_x1_e0, T, 3, true, false)                         \
  PM_GUARD_STEP_BLK(pm_guard_step_blk_##t##_p3_x1_e1, T, 3, true, true)                          \
  PM_GUARD_FREE_BLK(pm_guard_free_blkpad_##t##_p1_e0, T, 1, false)                               \
  PM_GUARD_FREE_BLK(pm_guard_free_blkpad_##t##_p1_e1, T, 1, true)                                \
  PM_GUARD_FREE_BLK(pm_guard_free_blkpad_##t##_p2_e0, T, 2, false)                               \
  PM_GUARD_FREE_BLK(pm_guard_free_blkpad_##t##_p2_e1, T, 2, true)                                \
  PM_GUARD_FREE_BLK(pm_guard_free_blkpad_##t##_p3_e0, T, 3, false)                               \
  PM_GUARD_FREE_BLK(pm_guard_free_blkpad_##t##_p3_e1, T, 3, true)                                \
  PM_GUARD_FREE_BLK(pm_guard_free_blkpad_##t##_p4_e0, T, 4, false)                               \
  PM_GUARD_FREE_BLK(pm_guard_free_blkpad_##t##_p4_e1, T, 4, true)                                \
  PM_GUARD_APPLY_BLK(pm_guard_apply_blkpad_##t##_p4_e0, T, 4, false)                             \
  PM_GUARD_APPLY_BLK(pm_guard_apply_blkpad_##t##_p4_e1, T, 4, true)                              \
  PM_GUARD_FREE_ANY(pm_guard_free_blkbank_##t##_p1_e0, T, 1, false)                              \
  PM_GUARD_FREE_ANY(pm_guard_free_blkbank_##t##_p1_e1, T, 1, true)                               \
  PM_GUARD_FREE_ANY(pm_guard_free_blkbank_##t##_p2_e0, T, 2, false)                              \
  PM_GUARD_FREE_ANY(pm_guard_free_blkbank_##t##_p2_e1, T, 2, true)                               \
  PM_GUARD_FREE_ANY(pm_guard_free_blkbank_##t##_p3_e0, T, 3, false)                              \
  PM_GUARD_FREE_ANY(pm_guard_free_blkbank_##t##_p3_e1, T, 3, true)                               \
  PM_GUARD_FREE_ANY(pm_guard_free_blkbank_##t##_p4_e0, T, 4, false)                              \
  PM_GUARD_FREE_ANY(pm_guard_free_blkbank_##t##_p4_e1, T, 4, true)                               \
  PM_GUARD_APPLY_ANY(pm_guard_apply_blkbank_##t##_p1_e0, T, 1, false)                            \
  PM_GUARD_APPLY_ANY(pm_guard_apply_blkbank_##t##_p1_e1, T, 1, true)                             \
  PM_GUARD_APPLY_ANY(pm_guard_apply_blkbank_##t##_p2_e0, T, 2, false)                            \
  PM_GUARD_APPLY_ANY(pm_guard_apply_blkbank_##t##_p2_e1, T, 2, true)                             \
  PM_GUARD_APPLY_ANY(pm_guard_apply_blkbank_##t##_p3_e0, T, 3, false)                            \
  PM_GUARD_APPLY_ANY(pm_guard_apply_blkbank_##t##_p3_e1, T, 3, true)                             \
  PM_GUARD_APPLY_ANY(pm_guard_apply_blkbank_##t##_p4_e0, T, 4, false)                            \
  PM_GUARD_APPLY_ANY(pm_guard_apply_blkbank_##t##_p4_e1, T, 4, true)
// StringLayout's padded three- and four-port runs, with the inert chunk's zero z given at run time.
#define PM_GUARD_STEP_DROP(name, T, P, X, E)                                                     \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_STEP(T), T z) {                                  \
    kernels::step_modes<T, P, X, E, false>(n, q, v, dk, cq, y0, w, x, e, h, oe, on, Fixed<P>{}, z); \
  }
#define PM_GUARD_FREE_DROP(name, T, P)                                                           \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_FREE(T), T z) {                                  \
    kernels::free_modes<T, P, true, false>(n, dv, q, v, dk, cq, y0, w, e, h, out, Fixed<P>{}, z); \
  }
#define PM_GUARD_APPLY_DROP(name, T, P, E)                                                       \
  extern "C" PM_NOINLINE void name(PM_GUARD_ARGS_APPLY(T), T z) {                                 \
    (void)kernels::apply_modes<T, P, E, false, false>(n, q, v, dv, y0, dsp, w, e, h, out, Fixed<P>{}, z); \
  }
#define PM_GUARD_DROP_TYPE(t, T)                                                                 \
  PM_GUARD_STEP_DROP(pm_guard_step_drop_##t##_p3_x0_e0, T, 3, false, false)                      \
  PM_GUARD_STEP_DROP(pm_guard_step_drop_##t##_p3_x0_e1, T, 3, false, true)                       \
  PM_GUARD_STEP_DROP(pm_guard_step_drop_##t##_p3_x1_e0, T, 3, true, false)                       \
  PM_GUARD_STEP_DROP(pm_guard_step_drop_##t##_p3_x1_e1, T, 3, true, true)                        \
  PM_GUARD_FREE_DROP(pm_guard_free_drop_##t##_p3_e1, T, 3)                                       \
  PM_GUARD_FREE_DROP(pm_guard_free_drop_##t##_p4_e1, T, 4)                                       \
  PM_GUARD_APPLY_DROP(pm_guard_apply_drop_##t##_p4_e0, T, 4, false)                              \
  PM_GUARD_APPLY_DROP(pm_guard_apply_drop_##t##_p4_e1, T, 4, true)
// The board's dot blocks (ModalBank::multi_dot: blocks of eight ports and one of the rest).
#define PM_GUARD_DOT(t, T, B)                                                                    \
  extern "C" PM_NOINLINE void pm_guard_dot_##t##_b##B(PM_GUARD_ARGS_DOT(T)) {                     \
    kernels::dot_block<T, B>(n, w, x, out);                                                       \
  }
#define PM_GUARD_DOT_TYPE(t, T)                                                                  \
  PM_GUARD_DOT(t, T, 1) PM_GUARD_DOT(t, T, 2) PM_GUARD_DOT(t, T, 3) PM_GUARD_DOT(t, T, 4)        \
  PM_GUARD_DOT(t, T, 5) PM_GUARD_DOT(t, T, 6) PM_GUARD_DOT(t, T, 7) PM_GUARD_DOT(t, T, 8)
// clang-format on

PM_GUARD_TYPE(d, double)
PM_GUARD_TYPE(f, float)
PM_GUARD_DROP_TYPE(d, double)
PM_GUARD_DROP_TYPE(f, float)
PM_GUARD_DOT_TYPE(d, double)
PM_GUARD_DOT_TYPE(f, float)

namespace {

#define PM_GUARD_FN(name) reinterpret_cast<std::uintptr_t>(&name)
#define PM_STEP_ENTRY(t, T, P, X, E)                                                                  \
  Entry {                                                                                             \
    "pm_guard_step_" #t "_p" #P "_x" #X "_e" #E, PM_GUARD_FN(pm_guard_step_##t##_p##P##_x##X##_e##E), \
        chunk_vectors<T, P>() * step_ops(P, X, E),                                                    \
        scalar_budget(2 * P, step_passes<T, P, (X) != 0, (E) != 0>())                                 \
  }
#define PM_FREE_ENTRY(kind, t, T, P, E, Tail)                                                             \
  Entry {                                                                                                 \
    "pm_guard_free_" #kind "_" #t "_p" #P "_e" #E, PM_GUARD_FN(pm_guard_free_##kind##_##t##_p##P##_e##E), \
        chunk_vectors<T, P>() * free_ops(P, E), (Tail) ? -1 : scalar_budget(P)                            \
  }
#define PM_APPLY_ENTRY(kind, t, T, P, E, Tail)                                                              \
  Entry {                                                                                                   \
    "pm_guard_apply_" #kind "_" #t "_p" #P "_e" #E, PM_GUARD_FN(pm_guard_apply_##kind##_##t##_p##P##_e##E), \
        chunk_vectors<T, P>() * apply_ops(P, E), (Tail) ? -1 : scalar_budget(P)                             \
  }
// The blocked kernels, with the same minima (step: StringLayout's runs; blkpad: its padded free
// pass and four-port apply; blkbank: a layout string's own bank, with the tail).
#define PM_STEP_BLK_ENTRY(t, T, P, X, E)                                                                    \
  Entry {                                                                                                   \
    "pm_guard_step_blk_" #t "_p" #P "_x" #X "_e" #E,                                                        \
        PM_GUARD_FN(pm_guard_step_blk_##t##_p##P##_x##X##_e##E), chunk_vectors<T, P>() * step_ops(P, X, E), \
        scalar_budget(2 * P, step_passes<T, P, (X) != 0, (E) != 0>())                                       \
  }
#define PM_FREE_BLK_ENTRY(kind, t, T, P, E, Tail)                                                         \
  Entry {                                                                                                 \
    "pm_guard_free_" #kind "_" #t "_p" #P "_e" #E, PM_GUARD_FN(pm_guard_free_##kind##_##t##_p##P##_e##E), \
        chunk_vectors<T, P>() * free_ops(P, E), (Tail) ? -1 : scalar_budget(P)                            \
  }
#define PM_APPLY_BLK_ENTRY(kind, t, T, P, E, Tail)                                                          \
  Entry {                                                                                                   \
    "pm_guard_apply_" #kind "_" #t "_p" #P "_e" #E, PM_GUARD_FN(pm_guard_apply_##kind##_##t##_p##P##_e##E), \
        chunk_vectors<T, P>() * apply_ops(P, E), (Tail) ? -1 : scalar_budget(P)                             \
  }
#define PM_BLK_ENTRIES(t, T)                                                                                \
  PM_STEP_BLK_ENTRY(t, T, 1, 0, 0), PM_STEP_BLK_ENTRY(t, T, 1, 0, 1), PM_STEP_BLK_ENTRY(t, T, 1, 1, 0),     \
      PM_STEP_BLK_ENTRY(t, T, 1, 1, 1), PM_STEP_BLK_ENTRY(t, T, 2, 0, 0), PM_STEP_BLK_ENTRY(t, T, 2, 0, 1), \
      PM_STEP_BLK_ENTRY(t, T, 2, 1, 0), PM_STEP_BLK_ENTRY(t, T, 2, 1, 1), PM_STEP_BLK_ENTRY(t, T, 3, 0, 0), \
      PM_STEP_BLK_ENTRY(t, T, 3, 0, 1), PM_STEP_BLK_ENTRY(t, T, 3, 1, 0), PM_STEP_BLK_ENTRY(t, T, 3, 1, 1), \
      PM_FREE_BLK_ENTRY(blkpad, t, T, 1, 0, false), PM_FREE_BLK_ENTRY(blkpad, t, T, 1, 1, false),           \
      PM_FREE_BLK_ENTRY(blkpad, t, T, 2, 0, false), PM_FREE_BLK_ENTRY(blkpad, t, T, 2, 1, false),           \
      PM_FREE_BLK_ENTRY(blkpad, t, T, 3, 0, false), PM_FREE_BLK_ENTRY(blkpad, t, T, 3, 1, false),           \
      PM_FREE_BLK_ENTRY(blkpad, t, T, 4, 0, false), PM_FREE_BLK_ENTRY(blkpad, t, T, 4, 1, false),           \
      PM_APPLY_BLK_ENTRY(blkpad, t, T, 4, 0, false), PM_APPLY_BLK_ENTRY(blkpad, t, T, 4, 1, false),         \
      PM_FREE_BLK_ENTRY(blkbank, t, T, 1, 0, true), PM_FREE_BLK_ENTRY(blkbank, t, T, 1, 1, true),           \
      PM_FREE_BLK_ENTRY(blkbank, t, T, 2, 0, true), PM_FREE_BLK_ENTRY(blkbank, t, T, 2, 1, true),           \
      PM_FREE_BLK_ENTRY(blkbank, t, T, 3, 0, true), PM_FREE_BLK_ENTRY(blkbank, t, T, 3, 1, true),           \
      PM_FREE_BLK_ENTRY(blkbank, t, T, 4, 0, true), PM_FREE_BLK_ENTRY(blkbank, t, T, 4, 1, true),           \
      PM_APPLY_BLK_ENTRY(blkbank, t, T, 1, 0, true), PM_APPLY_BLK_ENTRY(blkbank, t, T, 1, 1, true),         \
      PM_APPLY_BLK_ENTRY(blkbank, t, T, 2, 0, true), PM_APPLY_BLK_ENTRY(blkbank, t, T, 2, 1, true),         \
      PM_APPLY_BLK_ENTRY(blkbank, t, T, 3, 0, true), PM_APPLY_BLK_ENTRY(blkbank, t, T, 3, 1, true),         \
      PM_APPLY_BLK_ENTRY(blkbank, t, T, 4, 0, true), PM_APPLY_BLK_ENTRY(blkbank, t, T, 4, 1, true)
#define PM_ENTRIES(t, T)                                                                        \
  PM_STEP_ENTRY(t, T, 1, 0, 0), PM_STEP_ENTRY(t, T, 1, 0, 1), PM_STEP_ENTRY(t, T, 1, 1, 0),     \
      PM_STEP_ENTRY(t, T, 1, 1, 1), PM_STEP_ENTRY(t, T, 2, 0, 0), PM_STEP_ENTRY(t, T, 2, 0, 1), \
      PM_STEP_ENTRY(t, T, 2, 1, 0), PM_STEP_ENTRY(t, T, 2, 1, 1), PM_STEP_ENTRY(t, T, 3, 0, 0), \
      PM_STEP_ENTRY(t, T, 3, 0, 1), PM_STEP_ENTRY(t, T, 3, 1, 0), PM_STEP_ENTRY(t, T, 3, 1, 1), \
      PM_FREE_ENTRY(pad, t, T, 1, 0, false), PM_FREE_ENTRY(pad, t, T, 1, 1, false),             \
      PM_FREE_ENTRY(pad, t, T, 2, 0, false), PM_FREE_ENTRY(pad, t, T, 2, 1, false),             \
      PM_FREE_ENTRY(pad, t, T, 3, 0, false), PM_FREE_ENTRY(pad, t, T, 3, 1, false),             \
      PM_FREE_ENTRY(pad, t, T, 4, 0, false), PM_FREE_ENTRY(pad, t, T, 4, 1, false),             \
      PM_APPLY_ENTRY(pad, t, T, 4, 0, false), PM_APPLY_ENTRY(pad, t, T, 4, 1, false),           \
      PM_FREE_ENTRY(bank, t, T, 1, 0, true), PM_FREE_ENTRY(bank, t, T, 1, 1, true),             \
      PM_FREE_ENTRY(bank, t, T, 2, 0, true), PM_FREE_ENTRY(bank, t, T, 2, 1, true),             \
      PM_FREE_ENTRY(bank, t, T, 3, 0, true), PM_FREE_ENTRY(bank, t, T, 3, 1, true),             \
      PM_FREE_ENTRY(bank, t, T, 4, 0, true), PM_FREE_ENTRY(bank, t, T, 4, 1, true),             \
      PM_APPLY_ENTRY(bank, t, T, 1, 0, true), PM_APPLY_ENTRY(bank, t, T, 1, 1, true),           \
      PM_APPLY_ENTRY(bank, t, T, 2, 0, true), PM_APPLY_ENTRY(bank, t, T, 2, 1, true),           \
      PM_APPLY_ENTRY(bank, t, T, 3, 0, true), PM_APPLY_ENTRY(bank, t, T, 3, 1, true),           \
      PM_APPLY_ENTRY(bank, t, T, 4, 0, true), PM_APPLY_ENTRY(bank, t, T, 4, 1, true)

// The padded runs with the inert chunk's zero: the minima of the same kernels (the zero adds a vector
// add per port and vector after the last chunk).
#define PM_STEP_DROP_ENTRY(t, T, P, X, E)                                                                    \
  Entry {                                                                                                    \
    "pm_guard_step_drop_" #t "_p" #P "_x" #X "_e" #E,                                                        \
        PM_GUARD_FN(pm_guard_step_drop_##t##_p##P##_x##X##_e##E), chunk_vectors<T, P>() * step_ops(P, X, E), \
        scalar_budget(2 * P, step_passes<T, P, (X) != 0, (E) != 0>())                                        \
  }
#define PM_DROP_ENTRIES(t, T)                                                                              \
  PM_STEP_DROP_ENTRY(t, T, 3, 0, 0), PM_STEP_DROP_ENTRY(t, T, 3, 0, 1), PM_STEP_DROP_ENTRY(t, T, 3, 1, 0), \
      PM_STEP_DROP_ENTRY(t, T, 3, 1, 1), PM_FREE_BLK_ENTRY(drop, t, T, 3, 1, false),                       \
      PM_FREE_BLK_ENTRY(drop, t, T, 4, 1, false), PM_APPLY_BLK_ENTRY(drop, t, T, 4, 0, false),             \
      PM_APPLY_BLK_ENTRY(drop, t, T, 4, 1, false)
// A dot block: one multiply-add per port and vector of its four lanes; it has the scalar tail.
#define PM_DOT_ENTRY(t, T, B)                                             \
  Entry{"pm_guard_dot_" #t "_b" #B, PM_GUARD_FN(pm_guard_dot_##t##_b##B), \
        B * (kernels::kDotLanes / pm::simd::chunk_width<T, kernels::kDotLanes>()), -1}
#define PM_DOT_ENTRIES(t, T)                                                                  \
  PM_DOT_ENTRY(t, T, 1), PM_DOT_ENTRY(t, T, 2), PM_DOT_ENTRY(t, T, 3), PM_DOT_ENTRY(t, T, 4), \
      PM_DOT_ENTRY(t, T, 5), PM_DOT_ENTRY(t, T, 6), PM_DOT_ENTRY(t, T, 7), PM_DOT_ENTRY(t, T, 8)

const Entry kEntries[] = {PM_ENTRIES(d, double),     PM_ENTRIES(f, float),       PM_BLK_ENTRIES(d, double),
                          PM_BLK_ENTRIES(f, float),  PM_DROP_ENTRIES(d, double), PM_DROP_ENTRIES(f, float),
                          PM_DOT_ENTRIES(d, double), PM_DOT_ENTRIES(f, float)};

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
              pm::simd::to_string(pm::simd::kBackend), arch(), pm::kFastFma<float> ? 1 : 0,
              pm::kFastFma<double> ? 1 : 0, pm::simd::kWidth<double>, pm::simd::kWidth<float>);
  for (const Entry& e : kEntries) {
    std::printf("kernel %s %d %d %llx\n", e.symbol, e.min_vector, e.max_scalar,
                static_cast<unsigned long long>(e.address));
  }
  // Each kernel with the scalar tail on blocks and its contiguous twin hold the same
  // floating-point instructions: the same explicit vectors, and a tail the compiler vectorized
  // alike (mode_kernels.hpp, "Addressing": which tail modes run in vectors decides the sign of an
  // exactly zero increment). check_simd_guard.py requires it where the twins' type fuses its
  // multiply-add (kFastFma<T>), the only builds where a compiler can fold the increment's negation
  // into it; elsewhere the negation is an exact sign flip in every loop, and a difference in
  // counts (x86-64 at the SSE2 floor under clang 18 and 20 and CI's AppleClang: an instruction or
  // two) is a note. The padded kernels hold only explicit vectors, so their bits do not
  // depend on such a choice, and their counts may differ where the compiler unrolls or schedules
  // the two forms apart (clang -O3: two vector adds in the two-port double step); their minima
  // above guard them.
  constexpr const char* kBlocked = "_blkbank_";
  for (const Entry& e : kEntries) {
    std::string twin = e.symbol;
    if (const std::size_t at = twin.find(kBlocked); at != std::string::npos) {
      twin.replace(at, std::strlen(kBlocked), "_bank_");
      std::printf("twin %s %s\n", e.symbol, twin.c_str());
    }
  }
  return 0;
}
