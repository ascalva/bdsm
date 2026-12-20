#pragma once
// Floating-point rules: the source, not the compiler, decides how each multiply-add rounds.
//
// The build compiles without implicit contraction (pm_fp_rules in cmake/PmCompilerOptions.cmake:
// -ffp-contract=off on every GCC-compatible compiler; MSVC's /fp:precise does not contract
// unless /fp:contract is given), so a * b + c is a rounded product and a rounded sum wherever it
// is written. A multiply-add that should be fused is written as pm::fmadd(a, b, c): one rounding
// (std::fma) where the target has fast hardware FMA for the type, a * b + c with two roundings
// where it does not. Equal source then rounds equally in every function that inlines it, on
// every compiler, which is what keeps code that runs the same arithmetic on two paths (the
// contiguous-mode layout and the per-bank path, StringLayout and ModalBank) bit-identical.
//
// Fast FMA is what <cmath> reports: FP_FAST_FMAF for float, FP_FAST_FMA for double. So arm64
// fuses both; x86-64 fuses only when built for the FMA extension (-mfma, -march=haswell or
// later; the macOS SDK defines the macros there, glibc only when the compiler predefines
// __FP_FAST_FMA*, which GCC does and clang does not); MSVC's headers define neither, so MSVC
// never fuses. The Cortex-M7 preset builds for fpv5-d16 (cmake/toolchains/
// arm-none-eabi-cortex-m7.cmake), a double-precision FPU whose fused multiply-add takes both
// precisions; whether float and double fuse there is whether newlib's <cmath> defines
// FP_FAST_FMAF and FP_FAST_FMA for it, which the embedded-m7 CI job prints in its build log
// beside GCC's __FP_FAST_FMAF and __FP_FAST_FMA (tests/embedded/firmware_smoke.cpp). A
// single-precision unit (fpv5-sp-d16) has no double multiply-add, so double never fuses there.
// The fmadd calls sit where Apple clang (-ffp-contract=on, the reference toolchain before this
// rule) contracted, so on arm64 the reference output did not change.
//
// clang's rule, which the calls reproduce: in one expression, a + or - whose operand is a
// product fuses with that product, the left operand's product first: a * b + c * d is
// fmadd(a, b, c * d), c - a * b is fmadd(-a, b, c), x += a * b is x = fmadd(a, b, x), and in
// a * b * c + d the product fused is (a * b) * c. Negating an operand is exact, so fmadd(-a, b,
// c) and c - a * b round alike when they do not fuse.

#include <cmath>
#include <type_traits>

#include "pm/config.hpp"

namespace pm {

/// Whether fmadd<T> fuses on this target (fast hardware FMA for T, from <cmath>).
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
/// every caller. In a constant expression it is the unfused form (std::fma is constexpr only
/// from C++23); nothing in the core evaluates it at compile time.
template <class T>
PM_ALWAYS_INLINE constexpr T fmadd(T a, T b, T c) noexcept PM_NONBLOCKING {
  if constexpr (kFastFma<T>) {
    if (!std::is_constant_evaluated()) return std::fma(a, b, c);
  }
  return a * b + c;
}

}  // namespace pm
