// The SIMD guard (ADR-0003 6.2: "a benchmark or an instruction-count check guards every one"):
// every string kernel the audio path runs, compiled as the build compiles the core (the same
// flags, one instruction-set level), out of line under a fixed name, so that check_simd_guard.py
// can count its instructions in this executable's object code. Run, the executable prints one
// line per kernel: its symbol, the least number of vector floating-point instructions its main
// loops hold (one chunk: J = L / W vectors, each with the per-vector operations counted below; the
// padded fused step takes them in passes, step_pass_vectors, which together hold the same), and,
// for a kernel without the scalar tail, the most scalar floating-point instructions it may hold
// (the final reduction trees and widenings). A kernel the compiler turned scalar holds no vector
// instruction and about L times its vector count in scalar ones, and fails both.
//
// The minima count the operations the source asks for per vector, where no exact transformation
// can remove one: the free increment's two multiply-adds and its product (its negation can fold
// into a subtraction), the effort sums (P multiply-adds and the multiply-add by y0 each), the
// state update's sum and multiply-add, the velocity's sum, and one multiply-add per port and
// partial sum. An unfused build (no fast FMA) has more, never fewer.

#include <cstddef>
#include <cstdint>
#include <cstdio>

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

// The final trees: per output sum and pass, a scalar pairwise add, then the adds joining the
// passes' sums and a widening in float (at most 2 per pass); slack 4.
constexpr int scalar_budget(int sums, int passes = 1) { return 2 * passes * sums + 4; }

template <class T, int P>
constexpr int step_passes() {
  return kernels::lanes_for<P>() / kernels::kWidthFor<T, P> / kernels::step_pass_vectors<T, P>();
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
  PM_GUARD_APPLY(pm_guard_apply_bank_##t##_p4_e1, T, 4, true, true)
// clang-format on

PM_GUARD_TYPE(d, double)
PM_GUARD_TYPE(f, float)

namespace {

#define PM_GUARD_FN(name) reinterpret_cast<std::uintptr_t>(&name)
#define PM_STEP_ENTRY(t, T, P, X, E)                                                                  \
  Entry {                                                                                             \
    "pm_guard_step_" #t "_p" #P "_x" #X "_e" #E, PM_GUARD_FN(pm_guard_step_##t##_p##P##_x##X##_e##E), \
        chunk_vectors<T, P>() * step_ops(P, X, E), scalar_budget(2 * P, step_passes<T, P>())          \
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

const Entry kEntries[] = {PM_ENTRIES(d, double), PM_ENTRIES(f, float)};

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
  return 0;
}
