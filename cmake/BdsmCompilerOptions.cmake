# Shared compiler settings.
#
#   bdsm_warnings     - warning set for every first-party target
#   bdsm_core_rules   - core-only rules: no exceptions, no RTTI
#   bdsm_sanitizers   - flags selected by BDSM_SANITIZE

include(CheckCXXCompilerFlag)

add_library(bdsm_warnings INTERFACE)
if(MSVC)
  target_compile_options(bdsm_warnings INTERFACE /W4 /permissive- /Zc:__cplusplus /utf-8 /wd4324)
  if(BDSM_WERROR)
    target_compile_options(bdsm_warnings INTERFACE /WX)
  endif()
else()
  target_compile_options(bdsm_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wcast-align -Wnon-virtual-dtor
    -Wimplicit-fallthrough -Wnull-dereference -Wdouble-promotion)
  # Clang 20+: check BDSM_NONBLOCKING ([[clang::nonblocking]]) at compile time, in every
  # instantiation a target compiles (allocation, static locals, locks, calls to functions
  # not known to be nonblocking). -Wall does not enable it; BDSM_WERROR makes it an error, and
  # the tests (tests/cpp/CMakeLists.txt) make it one in every build.
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    check_cxx_compiler_flag(-Wfunction-effects BDSM_HAS_WFUNCTION_EFFECTS)
    if(BDSM_HAS_WFUNCTION_EFFECTS)
      target_compile_options(bdsm_warnings INTERFACE -Wfunction-effects)
    endif()
  endif()
  if(BDSM_WERROR)
    target_compile_options(bdsm_warnings INTERFACE -Werror)
  endif()
endif()

add_library(bdsm_core_rules INTERFACE)
if(MSVC)
  # /wd4577: cl warns C4577 ("'noexcept' used with no exception handling mode specified") on
  # a noexcept function compiled without C++ exception handling, and the core is noexcept
  # throughout. With /EHs-c- given explicitly, MSVC 19.52 (windows-2025, at de55400) built
  # bdsm_core without it; the flag keeps /WX from failing the core on it, as in LLVM's
  # no-exception MSVC build. core/CMakeLists.txt removes CMake's default /EHsc from the
  # core's flags, so /EHs-c- no longer overrides it (D9025, twice per core file in that run).
  target_compile_options(bdsm_core_rules INTERFACE /GR- /EHs-c- /wd4577)
  target_compile_definitions(bdsm_core_rules INTERFACE _HAS_EXCEPTIONS=0)
else()
  target_compile_options(bdsm_core_rules INTERFACE -fno-exceptions -fno-rtti)
endif()

# bdsm_fp_rules: no compiler contracts floating-point operations on its own, so the source
# decides every rounding. A multiply-add that should be fused is written as bdsm::fmadd
# (core/include/bdsm/fp.hpp): std::fma where the target has fast hardware FMA for the type
# (FP_FAST_FMAF, FP_FAST_FMA), a * b + c with two roundings elsewhere. Equal expressions then
# give equal results in every function that inlines them, on every compiler, and code that runs
# the same arithmetic on two paths (the M3 contiguous-mode layout and the per-bank path) stays
# bit-identical by construction.
#
# Implicit contraction is not decided per source expression in practice. GCC contracts late
# and across statements (its default, -ffp-contract=fast) and fused the free increment
# -(c_q (q + h v) + delta v) as c_q (q + h v) in one kernel and as delta v in the other (so
# 9aeee62 turned it off for GCC). Clang's -ffp-contract=on marks a * b + c in one expression as
# llvm.fmuladd, which the optimizer may still split: the loop vectorizer turns an fmuladd
# reduction into a vector product and an in-order sum, unfused, while the same statement stays
# fused in a loop it does not vectorize. AppleClang 17 (macos-15) failed the layout's
# bit-identity tests that Apple clang 21 passed. So -ffp-contract=off for every GCC-compatible
# compiler (GCC, Clang, AppleClang, IntelLLVM; clang-cl through /clang:). MSVC's /fp:precise,
# the default, has not contracted since Visual Studio 2022 (contractions became opt-in with
# /fp:contract, which the build never gives), and MSVC's headers define no FP_FAST_FMA*, so
# MSVC builds never fuse. Without FMA hardware (x86-64 without -mfma) nothing was fused anyway.
add_library(bdsm_fp_rules INTERFACE)
if(MSVC)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")  # clang-cl
    target_compile_options(bdsm_fp_rules INTERFACE /clang:-ffp-contract=off)
  endif()
else()
  target_compile_options(bdsm_fp_rules INTERFACE -ffp-contract=off)
endif()

add_library(bdsm_sanitizers INTERFACE)
if(BDSM_SANITIZE)
  if(MSVC)
    if("address" IN_LIST BDSM_SANITIZE)
      target_compile_options(bdsm_sanitizers INTERFACE /fsanitize=address)
    endif()
  else()
    list(JOIN BDSM_SANITIZE "," _bdsm_san)
    target_compile_options(bdsm_sanitizers INTERFACE -fsanitize=${_bdsm_san} -fno-omit-frame-pointer)
    target_link_options(bdsm_sanitizers INTERFACE -fsanitize=${_bdsm_san})
    if("undefined" IN_LIST BDSM_SANITIZE)
      # vptr needs RTTI for every polymorphic class it checks, and the core has none
      # (bdsm_core_rules): a test compiled with RTTI that calls a core class with virtual
      # functions (the engine facade's instruments) references a typeinfo that no object
      # file defines, which ELF linkers refuse. The check cannot apply to core types anyway.
      target_compile_options(bdsm_sanitizers INTERFACE -fno-sanitize-recover=undefined
                                                     -fno-sanitize=vptr)
      target_link_options(bdsm_sanitizers INTERFACE -fno-sanitize=vptr)
    endif()
  endif()
endif()
