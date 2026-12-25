#pragma once
// -- Core / fmadd: the source, not the compiler, decides how each multiply-add rounds -----------------------
// OBJECT:    bdsm::fmadd(a, b, c), the one way the core writes a multiply-add that may be fused, and
//            kFastFma<T>, whether it fuses for T on this target; bdsm::min_num(a, b), a minimum whose
//            sign for two zeros the source decides (-0 if either is), not the compiler.
// INVARIANT: fmadd<T>(a, b, c) is std::fma(a, b, c), one rounding, exactly where kFastFma<T>
//            holds (the target has fast hardware FMA for T, as <cmath> reports it), and a * b + c,
//            two roundings, everywhere else; the compiler fuses nothing on its own, so equal source
//            rounds equally in every function, on every compiler. min_num(a, b) == min_num(b, a)
//            bit for bit, -0 below +0, on every compiler (std::fmin is not, on x86-64's GCC).
// ENFORCED:  static: bdsm_fp_rules (cmake/BdsmCompilerOptions.cmake), linked PUBLIC to bdsm_core, builds
//            every target that links the core with -ffp-contract=off (GCC-compatible compilers);
//            test: test_simd.cpp's "every native operation equals the scalar reference bit for bit"
//            (on values that tell a fused result from an unfused one, bdsm::fmadd fuses exactly where
//            kFastFma<T>, in every build with native vectors: NEON, SSE2, AVX2), test_cluster.cpp's
//            "the host elimination adds each row's terms in the documented order and rounding" (the
//            build does not contract `d += a * a`), test_string_layout.cpp's "random scenes: the run
//            kernels and the per-bank path agree bit for bit" (the two paths this rule keeps
//            identical); CI's embedded-m7 job prints the Cortex-M7's FP_FAST_FMA and FP_FAST_FMAF
//            (tests/embedded/firmware_smoke.cpp); test_simd.cpp's "min_num: -0 below +0 and NaN
//            ignored, in either order" (min_num), and the job path's lockstep tests on CI's GCC job.
// SEE:       ADR-0003 2.5 (SIMD under the same rule), 2.6 (what differs across platforms), 6.6 (x86
//            and the fusing rule); cmake/BdsmCompilerOptions.cmake (bdsm_fp_rules: why contraction is
//            off, in full); simd/simd.hpp (the vector layer's fmadd follows this one).
//
// Floating-point rules: the source, not the compiler, decides how each multiply-add rounds.
//
// Why it matters. A fused multiply-add rounds a * b + c once; a product then a sum rounds twice,
// and the two results can differ in the last bit. The engine's results are bit for bit the same
// however its work is split (ADR-0003 2.1, its "Level 0"), and code that runs the same arithmetic on
// two paths must give the same bits on both: the contiguous-mode layout and the per-bank path
// (StringLayout and ModalBank), the SIMD kernels and their scalar reference. That holds only if
// every multiply-add rounds as its source says, in every function that inlines it.
//
// The rule. The build compiles without implicit contraction (bdsm_fp_rules in
// cmake/BdsmCompilerOptions.cmake: -ffp-contract=off on every GCC-compatible compiler; MSVC's
// /fp:precise does not contract unless /fp:contract is given), so a * b + c is a rounded product and
// a rounded sum wherever it is written. A multiply-add that should be fused is written as
// bdsm::fmadd(a, b, c): one rounding (std::fma) where the target has fast hardware FMA for the type,
// a * b + c with two roundings where it does not. Equal source then rounds equally in every function
// that inlines it, on every compiler, which is what keeps code that runs the same arithmetic on two
// paths (the contiguous-mode layout and the per-bank path, StringLayout and ModalBank)
// bit-identical.
//
// Where fmadd fuses. Fast FMA is what <cmath> reports: FP_FAST_FMAF for float, FP_FAST_FMA for
// double. So arm64 fuses both; x86-64 fuses only when built for the FMA extension (-mfma,
// -march=haswell or later; the macOS SDK defines the macros there, glibc only when the compiler
// predefines __FP_FAST_FMA*, which GCC does and clang does not); MSVC's headers define neither, so
// MSVC never fuses. The Cortex-M7 preset builds for fpv5-d16 (cmake/toolchains/
// arm-none-eabi-cortex-m7.cmake), a double-precision FPU whose fused multiply-add takes both
// precisions; whether float and double fuse there is whether newlib's <cmath> defines FP_FAST_FMAF
// and FP_FAST_FMA for it, which the embedded-m7 CI job prints in its build log beside GCC's
// __FP_FAST_FMAF and __FP_FAST_FMA (tests/embedded/firmware_smoke.cpp). A single-precision unit
// (fpv5-sp-d16) has no double multiply-add, so double never fuses there. A render is therefore
// bit-identical only on the same platform: across platforms the fusing differs (ADR-0003 2.6).
//
// Where the calls sit. The fmadd calls sit where Apple clang (-ffp-contract=on, the reference
// toolchain before this rule) contracted, so on arm64 the reference output did not change. clang's
// rule, which the calls reproduce: in one expression, a + or - whose operand is a product fuses with
// that product, the left operand's product first:
//
//   a * b + c * d     is   fmadd(a, b, c * d)
//   c - a * b         is   fmadd(-a, b, c)
//   x += a * b        is   x = fmadd(a, b, x)
//   a * b * c + d     is   fmadd(a * b, c, d): the product fused is (a * b) * c
//
// Negating an operand is exact, so fmadd(-a, b, c) and c - a * b round alike when they do not fuse.
//
// Why contraction is off rather than left to the compiler (cmake/BdsmCompilerOptions.cmake has the
// history). GCC contracts late and across statements, and fused one kernel's free increment
// differently from another's; clang's -ffp-contract=on lets the loop vectorizer split a fused
// reduction into a vector product and an in-order sum, unfused, while the same statement stays fused
// in a loop it does not vectorize. Either way the rounding followed the optimizer, not the source.
//
// Not here: the SIMD layer's vector fmadd (simd/simd.hpp), which follows this rule lane by lane; the
// summation orders that make a reduction reproducible (mode_kernels.hpp; ADR-0003 2.2).

#include <cmath>
#include <type_traits>

#include "bdsm/config.hpp"

namespace bdsm {

// ===========================================================================================================
// Whether a multiply-add fuses, and the multiply-add
// ===========================================================================================================

/// Whether fmadd<T> fuses on this target (fast hardware FMA for T, from <cmath>).
/// False by default; true for float where <cmath> defines FP_FAST_FMAF and for double where it
/// defines FP_FAST_FMA (the specializations below). Tests read it to know which rounding to expect.
template <class T>
inline constexpr bool kFastFma = false;
#if defined(FP_FAST_FMAF)
template <>
inline constexpr bool kFastFma<float> = true;
#endif
#if defined(FP_FAST_FMA)
template <>
inline constexpr bool kFastFma<double> = true;
#endif

/// a * b + c: fused (one rounding) where the target has fast FMA for T, else rounded product
/// then rounded sum. Never contracted or split by the compiler, so it rounds the same way in
/// every caller: the fused form is std::fma, which no compiler splits, and the unfused form is
/// a * b + c, which the build's -ffp-contract=off keeps unfused. In a constant expression it is the
/// unfused form (std::fma is constexpr only from C++23); nothing in the core evaluates it at compile
/// time. Real-time safe (BDSM_NONBLOCKING), inlined into every caller (BDSM_ALWAYS_INLINE).
template <class T>
BDSM_ALWAYS_INLINE constexpr T fmadd(T a, T b, T c) noexcept BDSM_NONBLOCKING {
  if constexpr (kFastFma<T>) {
    // At run time the fused instruction; in a constant expression, where std::fma is not yet
    // constexpr, the unfused form below.
    if (!std::is_constant_evaluated()) return std::fma(a, b, c);
  }
  return a * b + c;
}

// ===========================================================================================================
// The least of two numbers, the sign of a zero decided by the source
// ===========================================================================================================
//
// std::fmin(-0, +0) may return either zero: C leaves the sign of fmin's equal operands to the
// implementation. On x86-64, GCC calls glibc's fmin, which picks between two zeros by their order, not
// their sign, and in PR #19's first CI run (GCC 14, x86-64) the same `fmin(least, w)` over a cluster's
// contacts in step() and in the job path's tail gave -0 in one and +0 in the other: the audit's least
// contact work, in the scenes with two or more host contacts, every other value bit for bit alike. So
// the two copies of one expression had reached fmin differently. AArch64's FMINNM, what std::fmin
// compiles to there, returns -0 for two zeros in either order. min_num makes that the rule everywhere:
// of two equal values it returns -0 if either is -0 (IEEE 754-2019's minimumNumber), and otherwise it
// is std::fmin, whose result is then specified (the smaller number; a NaN ignored unless both are). It
// is symmetric, so no reordering of its operands changes a bit, and arm64's results are std::fmin's.

/// The least of a and b: -0 below +0, a NaN ignored unless both are NaN (IEEE 754-2019's
/// minimumNumber, AArch64's FMINNM). Symmetric in a and b, bit for bit, on every compiler. Used
/// where step() and the job path compute one minimum over values that can be zeros of either sign.
/// Real-time safe (BDSM_NONBLOCKING), inlined into every caller (BDSM_ALWAYS_INLINE).
template <class T>
BDSM_ALWAYS_INLINE T min_num(T a, T b) noexcept BDSM_NONBLOCKING {
  if (a == b) return std::signbit(a) ? a : b;  // equal, two zeros of either sign included: -0 first
  return std::fmin(a, b);                      // distinct, or a NaN: fmin's result is specified
}

}  // namespace bdsm
